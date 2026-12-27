# OrcaSlicer for the Snapmaker U1

OrcaSlicer's current development branch, plus the Snapmaker U1 parts it lacks. This is an unofficial fork, not
affiliated with Snapmaker or the OrcaSlicer project. Everything is AGPL-3.0, like both of them.

Snapmaker Orca branched from OrcaSlicer on 3 October 2025. This fork goes the other way round: it starts from
OrcaSlicer and adds a small set of U1 changes, so it can follow OrcaSlicer.

## Added to OrcaSlicer

- **Filament sync:** reads empty toolheads, the nozzle size and the flow type of each toolhead, and keeps the
  toolhead order. By James Norman (norjms).
- **Tool changes:** the options `tool_change_temprature_wait` and `delta_temperature` (Preheat delta temperature),
  and Snapmaker's 2026-12-04 machine G-code.
- **Presets:** the U1 process and filament presets OrcaSlicer lacks, under Snapmaker's names, so a project saved in
  Snapmaker Orca finds them. `scripts/import_snapmaker_profiles.py` writes them.

## Not included

- Snapmaker account, cloud printing, model library and print history. They depend on Snapmaker's own services and
  on its precompiled web interface.
- The Cool Steel Plate bed type, and separate speeds for the layers of the top support interface.

## Staying current

`python3 scripts/sync_upstream.py` merges OrcaSlicer and imports Snapmaker's newest presets. The *Sync U1 fork*
workflow does the same every Monday and opens a pull request.
