# OrcaSlicer for the Snapmaker U1

OrcaSlicer's current development branch, plus the Snapmaker U1 parts it lacks. This is an unofficial fork, not
affiliated with Snapmaker or the OrcaSlicer project. Everything is AGPL-3.0, like both of them.

Snapmaker Orca branched from OrcaSlicer on 3 October 2025. This fork goes the other way round: it starts from
OrcaSlicer and adds a small set of U1 changes, so it can follow OrcaSlicer.

## Added to OrcaSlicer

- **Snapmaker's pages for the U1:** its Device tab (printer list, camera, controls, files), its pre-print page with the
  toolhead mapping, and signing in to a Snapmaker account. They are Snapmaker's web interface and the code behind it,
  from Snapmaker Orca 2.4.0, in `src/slic3r/GUI/Snapmaker` and `resources/web/flutter_web`.
- **Filament sync:** reads empty toolheads, the nozzle size and the flow type of each toolhead, and keeps the
  toolhead order. By James Norman (norjms). Connecting on the Device tab is enough: the printer is found on the
  local network by its serial number.
- **Tool changes:** the options `tool_change_temprature_wait` and `delta_temperature` (Preheat delta temperature),
  and Snapmaker's 2026-12-04 machine G-code.
- **Presets:** the U1 process and filament presets OrcaSlicer lacks, under Snapmaker's names, so a project saved in
  Snapmaker Orca finds them. `scripts/import_snapmaker_profiles.py` writes them. The Generic PLA presets heat the bed to
  Snapmaker's 65 °C.

## Different from Snapmaker Orca

- Nothing is reported to Snapmaker: its crash reports, usage log and the PostHog tracker of its pages are left out.
- The server its pages load from answers this computer only, and hands out only those pages and the files the
  application registered with it. Snapmaker's listens on the network and serves any file by its path.
- Later Snapmaker releases sign in through a closed helper program. This fork uses the last version that did not, so
  signing in works for as long as Snapmaker's servers accept it. Printing on the local network does not need it.
- Account details that Snapmaker's pages log, such as the login token, are blanked in the log file.
- OrcaSlicer's own colour mixing is used in place of Snapmaker's.
- Not included: the Cool Steel Plate bed type, and separate speeds for the layers of the top support interface.

## Beside OrcaSlicer

The fork installs as its own application, *OrcaSlicer U1*, with its own settings folder (`OrcaSlicer-U1`). It never
offers OrcaSlicer's updates, which would replace it, and skips OrcaSlicer's online updates of the Snapmaker profiles,
which would remove the presets above. New versions of the fork are on its GitHub releases page.

## How the Snapmaker code is kept apart

`SnapmakerApp` holds everything Snapmaker's pages need of the application, which Snapmaker Orca spreads over its main
classes. OrcaSlicer's own files call it from few places: `MainFrame::show_snapmaker_device()`,
`Plater::print_with_snapmaker_page()`, `GUI_App::handle_web_request()` and `GUI_App::shutdown()`, and the home page
has a row for the account. Its build setup is `src/slic3r/GUI/Snapmaker/Snapmaker.cmake`. Keep it that way, so merging a new
OrcaSlicer rarely conflicts.

## Staying current

`python3 scripts/sync_upstream.py` merges OrcaSlicer and imports Snapmaker's newest presets. The *Sync U1 fork*
workflow does the same every Monday and opens a pull request.
