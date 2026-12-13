/************************************************************************

    ffmetadata.cpp

    tbc-export-metadata - Export ld-decode metadata into other formats
    Copyright (C) 2019-2023 Adam Sampson

    This file is part of tbc-tools.

    tbc-export-metadata is free software: you can redistribute it and/or
    modify it under the terms of the GNU General Public License as
    published by the Free Software Foundation, either version 3 of the
    License, or (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.

************************************************************************/

#include "ffmetadata.h"

#include "navigation.h"
#include "segments.h"
#include "timecodestream.h"

#include <QtGlobal>
#include <QDebug>
#include <QFile>
#include <QRegularExpression>
#include <QTextStream>
#include <vector>

#include "tbc/logging.h"

namespace {

struct FfmetadataChapter {
    qint32 startField = 0;
    qint32 endFieldExclusive = 0;
    QString title;
    QString comment;
};

QString escapeFfmetadataValue(const QString &value)
{
    QString sanitized = value;
    sanitized.replace(QRegularExpression(QStringLiteral("[\\r\\n]+")), QStringLiteral(" "));

    QString escaped;
    escaped.reserve(sanitized.size() * 2);
    for (const QChar c : sanitized) {
        if (c == QLatin1Char('\\')
            || c == QLatin1Char(';')
            || c == QLatin1Char('#')
            || c == QLatin1Char('=')) {
            escaped.append(QLatin1Char('\\'));
        }
        escaped.append(c);
    }
    return escaped;
}

bool clipChapterToRange(const FfmetadataChapter &source,
                        qint32 clipStartField,
                        qint32 clipEndFieldExclusive,
                        FfmetadataChapter *result)
{
    if (!result) {
        return false;
    }
    result->startField = qMax(source.startField, clipStartField);
    result->endFieldExclusive = qMin(source.endFieldExclusive, clipEndFieldExclusive);
    result->title = source.title;
    result->comment = source.comment;
    return result->endFieldExclusive > result->startField;
}

void insertMarkerChapterWithoutOverlap(std::vector<FfmetadataChapter> *chapters,
                                       const FfmetadataChapter &markerChapter)
{
    if (!chapters) {
        return;
    }
    if (markerChapter.endFieldExclusive <= markerChapter.startField) {
        return;
    }

    if (chapters->empty()) {
        chapters->push_back(markerChapter);
        return;
    }

    std::vector<FfmetadataChapter> merged;
    merged.reserve(chapters->size() + 2);

    bool inserted = false;
    for (const auto &chapter : *chapters) {
        if (markerChapter.endFieldExclusive <= chapter.startField) {
            if (!inserted) {
                merged.push_back(markerChapter);
                inserted = true;
            }
            merged.push_back(chapter);
            continue;
        }
        if (markerChapter.startField >= chapter.endFieldExclusive) {
            merged.push_back(chapter);
            continue;
        }

        if (chapter.startField < markerChapter.startField) {
            FfmetadataChapter head = chapter;
            head.endFieldExclusive = markerChapter.startField;
            if (head.endFieldExclusive > head.startField) {
                merged.push_back(head);
            }
        }

        if (!inserted) {
            merged.push_back(markerChapter);
            inserted = true;
        }

        if (markerChapter.endFieldExclusive < chapter.endFieldExclusive) {
            FfmetadataChapter tail = chapter;
            tail.startField = markerChapter.endFieldExclusive;
            if (tail.endFieldExclusive > tail.startField) {
                merged.push_back(tail);
            }
        }
    }

    if (!inserted) {
        merged.push_back(markerChapter);
    }

    *chapters = std::move(merged);
}

} // namespace

bool writeFfmetadata(TbcMetaData &metaData,
                     const QString &fileName,
                     qint32 startFrameOneBased,
                     qint32 lengthFrames,
                     bool includeVitcTimecode,
                     FfmetadataSegmentMode segmentMode,
                     ChaptersBy chaptersByChoice,
                     const QVector<ShotBoundary> &shotBoundaries)
{
    const auto videoParameters = metaData.getVideoParameters();

    // Select the appropriate timebase to make 0-based field numbers work
    const QString timeBase = (videoParameters.system == PAL || videoParameters.system == SECAM || videoParameters.system == MESECAM) ? "1/50" : "1001/60000";

    FieldRange exportRange;
    if (!resolveFieldRange(metaData, startFrameOneBased, lengthFrames, &exportRange)) {
        tbcDebug(QStringLiteral("writeFfmetadata: Could not resolve export start/length range"));
        return false;
    }
    const qint32 exportStartField = exportRange.startField;
    const qint32 exportEndFieldExclusive = exportRange.endFieldExclusive;

    // The timecode of the first exported frame. It need not have been read
    // from that frame: the stream counts back from the frames that were.
    QString vitcTimecode;
    if (includeVitcTimecode) {
        const TimecodeStream timecodeStream = TimecodeStream::fromVitc(metaData);
        const qint32 firstFrame = qMax<qint32>(1, startFrameOneBased) - 1;
        vitcTimecode = timecodeStream.timecodeAt(firstFrame).toString();
        if (!vitcTimecode.isEmpty()) {
            const qint32 frameCount = (exportEndFieldExclusive - exportStartField) / 2;
            const qint32 lastFrame = qBound<qint32>(firstFrame, firstFrame + frameCount - 1,
                                                    static_cast<qint32>(timecodeStream.frames().size()) - 1);
            const TimecodeStream::Run &run = timecodeStream.runs()[timecodeStream.frames()[firstFrame].run];
            if (timecodeStream.frames()[lastFrame].run != timecodeStream.frames()[firstFrame].run) {
                qInfo().noquote() << QStringLiteral("VITC timecode is not continuous over the export: the start "
                                                    "timecode %1 holds up to frame %2")
                                         .arg(vitcTimecode)
                                         .arg(run.firstFrame + run.length);
            }
        }
    }

    // Extract navigation information
    const NavigationInfo navInfo(metaData);
    std::vector<FfmetadataChapter> chapters;

    // Segments stored in the metadata take the place of the
    // LaserDisc navigation chapters (a tape has none; a disc has no segments)
    const QVector<SegmentChapter> segmentList = chaptersBy(metaData, segmentMode, chaptersByChoice, shotBoundaries);
    if (!segmentList.isEmpty()) {
        chapters.reserve(static_cast<size_t>(segmentList.size()) + 1);
        for (const SegmentChapter &segment : segmentList) {
            FfmetadataChapter candidate;
            candidate.startField = segment.startField;
            candidate.endFieldExclusive = segment.endFieldExclusive;
            candidate.title = segment.title;
            candidate.comment = segment.comment;
            FfmetadataChapter clipped;
            if (clipChapterToRange(candidate, exportStartField, exportEndFieldExclusive, &clipped)) {
                chapters.push_back(clipped);
            }
        }
    } else {
        chapters.reserve(navInfo.chapters.size() + 1);
        for (const auto &chapter : navInfo.chapters) {
            FfmetadataChapter candidate;
            candidate.startField = chapter.startField;
            candidate.endFieldExclusive = chapter.endField;
            candidate.title = QStringLiteral("Chapter %1").arg(chapter.number);
            FfmetadataChapter clipped;
            if (clipChapterToRange(candidate, exportStartField, exportEndFieldExclusive, &clipped)) {
                chapters.push_back(clipped);
            }
        }
    }

    if (videoParameters.userMarkerSelection > 0) {
        const qint32 markerFrame = videoParameters.userMarkerSelection;
        FieldRange markerRange;
        if (resolveFieldRange(metaData, markerFrame, 1, &markerRange)) {
            FfmetadataChapter markerChapter;
            markerChapter.startField = markerRange.startField;
            markerChapter.endFieldExclusive = markerRange.endFieldExclusive;
            markerChapter.comment = videoParameters.userMarkerComment.trimmed();
            markerChapter.title = markerChapter.comment.isEmpty()
                                      ? QStringLiteral("User Marker (%1)").arg(markerFrame)
                                      : markerChapter.comment;
            FfmetadataChapter clippedMarker;
            if (clipChapterToRange(markerChapter,
                                   exportStartField,
                                   exportEndFieldExclusive,
                                   &clippedMarker)) {
                insertMarkerChapterWithoutOverlap(&chapters, clippedMarker);
            }
        }
    }

    // Open the output file
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Text)) {
        tbcDebug(QStringLiteral("writeFfmetadata: Could not open file for output"));
        return false;
    }
    QTextStream stream(&file);

    // Write the header
    stream << ";FFMETADATA1\n";
    if (!vitcTimecode.isEmpty()) {
        stream << "timecode=" << escapeFfmetadataValue(vitcTimecode) << "\n";
    }

    // Write the chapter changes
    for (const auto &chapter : chapters) {
        stream << "\n";
        stream << "[CHAPTER]\n";
        stream << "TIMEBASE=" << timeBase << "\n";
        stream << "START=" << (chapter.startField - exportStartField) << "\n";
        stream << "END=" << (chapter.endFieldExclusive - exportStartField - 1) << "\n";
        stream << "title=" << escapeFfmetadataValue(chapter.title) << "\n";
        if (!chapter.comment.isEmpty()) {
            stream << "comment=" << escapeFfmetadataValue(chapter.comment) << "\n";
        }
    }

    if (!navInfo.stopCodes.empty()) {
        // Write the stop codes, as comments
        // XXX Is there a way to represent these properly?
        stream << "\n";
        for (qint32 field : navInfo.stopCodes) {
            if (field < exportStartField || field >= exportEndFieldExclusive) {
                continue;
            }
            stream << "; Stop code at " << (field - exportStartField) << "\n";
        }
    }

    // Done!
    file.close();
    return true;
}
