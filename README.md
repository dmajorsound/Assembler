# ADA - Audiotools Deployment Assistant

ADA installs and updates the students' audio toolkit for the course at HTL Spengergasse: plug-ins and apps from the vendors' websites and from GitHub, and Bernd's REAPER files (shortcuts, menus, scripts) in the right folders. One small app for macOS and Windows, in the look of Collector.

## For Bernd

- **Admin page** (`admin/index.html`): add an item by pasting the vendor's download link, upload your own REAPER files, write the message students see. "Publish" writes `manifest.json`, `icons/` and `files/` into this repository. You never push anything yourself.
- **The app** reads `manifest.json` every time it starts. Students see new items and updates right away, no new ADA needed.
- **The repository must be public** before students use ADA: the app reads it without a login. Until then ADA shows the four dmajorsound tools that are built in.

## How ADA notices updates

| Source | What ADA compares |
|---|---|
| Pasted link, "ADA checks the link itself" | what the vendor's server says about the file (ETag, last change, size) with the file ADA downloaded last time |
| Pasted link, "I type the version number" | the number you typed with the one ADA installed |
| GitHub release | the newest release with the installed version |
| Your own files | the revision (r1, r2 ...) with the one ADA copied |

The dmajorsound tools (Ahh!, Alfred, Binocular, OLAAF) are installed exactly like Collector does it, with only the picked plug-in formats.

## What ADA can't do

- Links to a web page, a login or a form: ADA needs the direct file link.
- Vendor apps like iLok License Manager or Native Access install their products themselves: ADA can install the vendor app, not the products inside it.

## Builds

GitHub Actions (`.github/workflows/build.yml`) builds `ADA_<version>_mac.dmg` and `ADA_<version>_win64.exe`. "Run workflow" with a tag (e.g. `v1.0`) publishes a release. A Linux run first checks the manifest reader, the shortcut merge and the Mac install script and draws the window (`ADA_window_pictures`).

Code: `src/` (JUCE, C++17). `Manifest` reads the list and asks what is newest, `Installed` finds what is on the computer, `Runner` downloads and installs, `Reaper` backs up and merges REAPER's settings, `MainComponent` is the window.
