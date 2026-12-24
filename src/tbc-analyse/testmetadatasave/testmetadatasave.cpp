/******************************************************************************
 * testmetadatasave.cpp
 * tbc-analyse - saving a decode whose field numbers repeat
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 GDH-Technologies LLC
 *
 * This file is part of tbc-tools.
 ******************************************************************************/

// vhs-decode covers a skipped field by writing the field before last again,
// under that field's number. Save Metadata used to turn such a .tbc.json into
// a .tbc.db with a row missing, report success, and then fail to reopen it.

// Tests must assert even in Release builds, where NDEBUG would otherwise
// compile every assert() away
#undef NDEBUG
#include <cassert>
#include <functional>
#include <iostream>

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

#include "tbcsource.h"

namespace {

constexpr qint32 FIELDS = 12;
constexpr qint32 FIELD_WIDTH = 910;
constexpr qint32 FIELD_HEIGHT = 263;

// Starts an operation and returns the success it reports
bool run(TbcSource &source, void (TbcSource::*finished)(bool), const std::function<void()> &start)
{
    QEventLoop loop;
    bool reported = false;
    bool success = false;
    const auto connection = QObject::connect(&source, finished, &loop, [&](bool result) {
        reported = true;
        success = result;
        loop.quit();
    });
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    start();
    loop.exec();
    QObject::disconnect(connection);
    assert(reported);
    return success;
}

// The number vhs-decode gives entry `position` (1-based) when it repeats field
// 5 at position 7: 1 2 3 4 5 6 5 7 9 10 11 12
qint32 decoderFieldNumber(qint32 position)
{
    if (position == 7) return 5;
    if (position == 8) return 7;
    return position;
}

qint64 fileLocOf(qint32 position)
{
    return 1000000 + 675840 * static_cast<qint64>(position == 7 ? 5 : position);
}

void writeSource(const QString &tbcPath, bool repeatedNumbers)
{
    QFile tbc(tbcPath);
    assert(tbc.open(QIODevice::WriteOnly));
    assert(tbc.resize(static_cast<qint64>(FIELD_WIDTH) * FIELD_HEIGHT * 2 * FIELDS));
    tbc.close();

    TbcMetaData metaData;
    TbcMetaData::VideoParameters vp;
    vp.system = NTSC;
    vp.fieldWidth = FIELD_WIDTH;
    vp.fieldHeight = FIELD_HEIGHT;
    vp.sampleRate = 14318181.818181818;
    vp.black16bIre = 16384;
    vp.white16bIre = 54016;
    vp.blanking16bIre = 16384;
    vp.colourBurstStart = 74;
    vp.colourBurstEnd = 110;
    vp.activeVideoStart = 134;
    vp.activeVideoEnd = 894;
    vp.tapeFormat = QStringLiteral("VIDEO8");
    vp.isValid = true;
    metaData.setVideoParameters(vp);

    for (qint32 position = 1; position <= FIELDS; position++) {
        TbcMetaData::Field field;
        field.isFirstField = (position % 2) == 1;
        field.syncConf = 45;
        field.fileLoc = fileLocOf(position);
        field.dropOuts.append(100 + position, 200 + position, 30);
        metaData.appendField(field);
    }
    if (repeatedNumbers) {
        for (qint32 position = 1; position <= FIELDS; position++) {
            TbcMetaData::Field field = metaData.getField(position);
            field.seqNo = decoderFieldNumber(position);
            metaData.updateField(field, position);
        }
        assert(!metaData.checkFieldNumbering().isValid);
    }
    assert(metaData.write(tbcPath + QStringLiteral(".json")));
}

void checkSavedFile(const QString &path)
{
    TbcMetaData saved;
    assert(saved.read(path));
    assert(saved.checkFieldNumbering().isValid);
    assert(saved.getNumberOfFields() == FIELDS);
    for (qint32 position = 1; position <= FIELDS; position++) {
        // Every entry still describes the field at its position in the .tbc
        const TbcMetaData::Field field = saved.getField(position);
        assert(field.seqNo == position);
        assert(field.isFirstField == ((position % 2) == 1));
        assert(field.fileLoc == fileLocOf(position));
        assert(field.dropOuts.size() == 1);
        assert(field.dropOuts.startx(0) == 100 + position);
    }
}

void testSave(bool repeatedNumbers, qint32 expectedRenumbered)
{
    QTemporaryDir dir;
    assert(dir.isValid());
    const QString tbcPath = dir.filePath(QStringLiteral("capture.tbc"));
    const QString jsonPath = tbcPath + QStringLiteral(".json");
    const QString dbPath = tbcPath + QStringLiteral(".db");
    writeSource(tbcPath, repeatedNumbers);

    QFile original(jsonPath);
    assert(original.open(QIODevice::ReadOnly));
    const QByteArray originalJson = original.readAll();
    original.close();

    TbcSource source(nullptr);
    assert(run(source, &TbcSource::finishedLoading, [&] { source.loadSource(tbcPath); }));

    // Opening alone changes nothing
    assert(source.takeRenumberedFields() == 0);
    assert(!QFile::exists(dbPath));

    assert(run(source, &TbcSource::finishedSaving, [&] { source.saveSourceMetadata(); }));
    assert(source.takeRenumberedFields() == expectedRenumbered);
    assert(source.takeRenumberedFields() == 0); // reported once

    checkSavedFile(dbPath);
    checkSavedFile(jsonPath);

    // The metadata as the decoder wrote it survives as the backup
    QFile backup(jsonPath + QStringLiteral(".bup"));
    assert(backup.open(QIODevice::ReadOnly));
    assert(backup.readAll() == originalJson);

    // What the window does next: reload, which opens the new database
    source.unloadSource();
    assert(run(source, &TbcSource::finishedLoading, [&] { source.loadSource(tbcPath); }));
    assert(source.getCurrentMetadataFilename() == dbPath);

    // A second save has nothing left to renumber
    assert(run(source, &TbcSource::finishedSaving, [&] { source.saveSourceMetadata(); }));
    assert(source.takeRenumberedFields() == 0);
    checkSavedFile(dbPath);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    testSave(true, 2);
    testSave(false, 0);

    std::cout << "testmetadatasave: all tests passed\n";
    return 0;
}
