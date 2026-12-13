## tbc-export-metadata
This application reads ld-decode metadata (`.db` or `.json`) and exports information in standard formats that other tools can read. It can also write decode-export JSON (`.export.json`) directly from SQLite metadata. At present, it can export:

- Decode export metadata JSON (`--export-json` / `--output-json`)
- Per-frame signal quality information from the VITS test signals, as CSV
- Per-frame LaserDisc VBI control signals, as CSV
- LaserDisc navigation information, as Audacity labels
- LaserDisc navigation information, as FFMETADATA1 (which FFmpeg can use to add chapter navigation to a video file, including VITC `timecode` when available)
- [Segments](tbc-segments-glossary.md#segment) stored in the metadata (found by tbc-segments or edited in tbc-analyse), as FFMETADATA1 chapters in place of the LaserDisc navigation chapters, rebased to the `--start`/`--length` window so a per-segment export carries its own chapters; or [chapters by](tbc-segments-glossary.md#chapters-by) scene or shot
- The segment report (segments, [shot boundaries](tbc-segments-glossary.md#shot-boundary), scenes, shots, events and their frame ranges) as JSON, from the metadata alone
- FFmpeg readvitc filter style VITC text, as `lavfi.readvitc.*` key lines for every frame
- The per-frame timecode track rebuilt from VITC, as CSV
- Closed Captions, as SCC format (which tools like [ttconv](https://github.com/sandflow/ttconv) can read)

Syntax:

tbc-export-metadata \<options> \<input>

```
Options:
  -h, --help                Displays help on commandline options.
  --help-all                Displays help including Qt specific options.
  -v, --version             Displays version information.
  -d, --debug               Show debug
  -q, --quiet               Suppress info and warning messages
  -g, --gui                 Launch metadata export GUI
  --input <file>            Specify input metadata file
  --input-sqlite <file>     Alias for --input
  --export-json             Write decode export metadata JSON (<input>.export.json by default)
  --output-json <file>      Specify decode export metadata JSON output file (implies --export-json)
  --vits-csv <file>         Write VITS information as CSV
  --vbi-csv <file>          Write VBI information as CSV
  --audacity-labels <file>  Write navigation information as Audacity labels
  --ffmetadata <file>       Write navigation information as FFMETADATA1 (includes VITC timecode when available)
  --ffmetadata-no-vitc-timecode  Disable FFmpeg-style VITC timecode output in FFMETADATA
  --start <frame>           FFMETADATA / segments JSON export start frame (1-based)
  --length <frames>         FFMETADATA / segments JSON export frame length
  --ffmetadata-all-segments Write a chapter for every stored segment, disabled ones included
                            (default: enabled segments only)
  --ffmetadata-no-segments  Ignore stored segments; write LaserDisc navigation chapters only
  --ffmetadata-chapters-by <segment|scene|shot>
                            Chapters by segment (default), scene or shot
  --segments-json <file>    Write the segment report (stored or derived segments, shot boundaries, scenes, shots, events,
                            frame ranges) as JSON; '-' for stdout
  --ffmpeg-vitc <file>      Write FFmpeg readvitc filter style VITC text (lavfi.readvitc.*)
  --timecode-csv <file>     Write the per-frame timecode track rebuilt from VITC as CSV
  --timecode-mov <file>     Write the timecode track as a QuickTime file holding only a timecode track, one sample per unbroken run (for muxing into a MOV)
  --timecode-srt <file>     Write the timecode track as SubRip text, one cue per frame (for muxing into an MKV)
  --start <frame>           FFMETADATA and timecode track export start frame (1-based)
  --length <frames>         FFMETADATA and timecode CSV export frame length
  --closed-captions <file>  Write closed captions as Scenarist SCC V1.0 format

Arguments:
  input                     Specify input metadata file
```

### Segments as chapters

When the metadata holds [segments](tbc-segments-glossary.md#segment) (`segments` in the JSON, the
`segment` table in the SQLite database; written by `tbc-segments
--write-segments` or tbc-analyse's Segments viewer), `--ffmetadata` writes one
`[CHAPTER]` per enabled segment instead of the LaserDisc navigation chapters.
`START`/`END` are the segment's 0-based fields rebased to the export start
field, so the same `--start`/`--length` tbc-video-export runs with produces
chapters that land correctly in that export, including a per-segment export.
The chapter title is the segment's title, or `Segment N` (N is the segment
id); a segment comment becomes the chapter `comment`. The legacy single user
marker is still spliced in. `--ffmetadata-all-segments` includes disabled
segments; `--ffmetadata-no-segments` restores the navigation-only output. A
decode without stored segments is unchanged.

`--ffmetadata-chapters-by scene` or `shot` replaces each content span's
chapter with its [scenes](tbc-segments-glossary.md#scene) or
[shots](tbc-segments-glossary.md#shot), worked out from the
[shot boundaries](tbc-segments-glossary.md#shot-boundary) and titled with
their [titles](tbc-segments-glossary.md#title) (an untitled scene is
`<span title> · scene n`, a shot `<scene title> · n`). Under the default
(enabled segments) only scenes or shots
[enabled](tbc-segments-glossary.md#enabled) at that level are written. The
shot boundaries are the ones stored in the `.tbc.db`; for tbc-analyse's export
snapshot (which has no `.tbc.db`) the `<snapshot>.shot-boundaries.json`
sidecar it writes beside it; else a detection over the file. The default is
one chapter per segment, as before.

`--segments-json` writes tbc-segments' report (schema 1) from the metadata
alone: the stored segments (derived when none are stored), the events
derived from the field records and any stored picture metrics, the
[shot boundaries](tbc-segments-glossary.md#shot-boundary) (stored, else
detected), the `scenes` and `shots` worked out from them, and each item's
1-based `startFrame`/`lengthFrames` under the
mixed-frame rule, so a caller can export by content span, scene or shot with
`tbc-video-export --start/--length` and know the ranges tile the tape. No TBC
is read. See `docs/Tools/tbc-segments.md` and the [glossary](tbc-segments-glossary.md).

### Timecode track

`--ffmpeg-vitc` writes the VITC exactly as each frame gave it. `--timecode-csv` and the FFMETADATA `timecode` line use the timecode track rebuilt from it instead:

- Both fields of every frame are read. A reading is trusted when the two fields agree, or when another frame within ten seconds continues the same count, so an isolated misread is dropped.
- Frames with no trusted reading are counted on from the frames before them, and the frames ahead of the first reading are counted back from it.
- A different count starts a new run (an edit on the tape) only when the running count does not come back within a second, so a repeated frame does not break the track.

The FFMETADATA `timecode` is the timecode of the first exported frame (`--start`), whether or not that frame itself carried readable VITC. If the timecode is not continuous over the export, the tool says up to which frame the start timecode holds.

The CSV has one row per frame:

```csv
frame,timecode,source,run,userBits
1,10:00:00:00,filled,1,
11,10:00:00:10,vitc,1,00000000
301,11:00:00:00,vitc,2,00000000
```

- `frame`: 1-based frame number in the TBC
- `timecode`: `HH:MM:SS:FF`, or `HH:MM:SS;FF` for drop-frame; empty when the capture has no usable VITC
- `source`: `vitc` (read from this frame), `filled` (counted on from other frames) or `none`
- `run`: number of the unbroken stretch of timecode the frame belongs to
- `userBits`: the eight VITC binary groups as hex, first group last; only for frames that were read

### Timecode track files for muxing

A start timecode alone is wrong from the first break in the timecode onwards. These two options write the whole track for the exported range (`--start`/`--length`) in a form a container can hold. `tbc-video-export --export-metadata` uses them itself; see below for what ends up in the export.

- `--timecode-mov <file>` writes a QuickTime file with nothing in it but a timecode (`tmcd`) track. The track has one sample per run, lasting as long as the run, so a break in the timecode on the tape is a break in the track at the same frame. Drop-frame timecode is flagged as such.
- `--timecode-srt <file>` writes SubRip text with one cue per frame. Each cue is shown for exactly its frame and holds that frame's timecode.

Neither writes a file when the range has no usable VITC (an existing file of that name is removed).

What an export made with `tbc-video-export --export-metadata` carries:

| Container | Timecode in the file |
| --- | --- |
| MOV | A timecode track with one sample per run, copied from the `--timecode-mov` file. |
| MKV | A subtitle track named `Timecode` with one cue per frame, not shown unless selected, plus the `TIMECODE` tag with the start timecode. The cue file is kept beside the export as `<name>.timecode.srt`. |
| MP4, MXF | The start timecode only, as before. |

Matroska has no timecode track type, which is why MKV gets a text track. Players list it with the subtitles; editors do not read it as timecode.
