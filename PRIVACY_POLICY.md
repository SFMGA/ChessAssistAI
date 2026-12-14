# Privacy policy — Chess Assist AI

Last updated: 2026-12-14. Replace `[developer name]` and `[contact address]` before you
distribute the app.

## Summary

Chess Assist AI works entirely on your device. It has no accounts, no servers, no
analytics, no advertising and no tracking, and it makes no network requests.

## What the app stores on your device

| Data | When | Where |
|---|---|---|
| Games (moves as PGN, players' names you type, result, date, opening, move times, review results) | When you play, record, import or review a game | App's private storage (SwiftData) |
| Exercises and your attempts | Generated from your reviewed games | same |
| Your player profile (statistics computed from your reviewed games) | After reviews | same |
| Opening books you import or build | When you import a `.bin` file or build a book from PGN | same |
| Board profiles for screenshot recognition: a 256 × 256 greyscale crop of the board from a start-position screenshot you choose | Only when you save a board profile | same |
| Engine settings, app settings, benchmark results | When you change settings or run a benchmark | same |
| Capture status (moves recognised so far) shared between the app and its screen-recording extension | During and after a screen-capture session | App Group container on the device |

## Camera, photos and screen recording

- **Camera:** frames are analysed in memory to follow the moves on a physical board.
  Camera frames are never saved and never leave the device.
- **Photos and videos you pick:** read once to recognise positions. The app does not keep
  a copy, except the board crop described above if you save a board profile.
- **Screen recording (ReplayKit):** starts only when you start it from the system
  broadcast picker, and iOS shows a recording indicator while it runs. Frames are
  analysed in memory by the extension to record the moves of a game; they are not saved.
  During a screen capture the app shows no engine analysis; analysis is available after
  the session ends.

## Sharing

Nothing is shared unless you share it yourself (for example by sharing a PGN or FEN
through the iOS share sheet, or exporting a backup file to a location you choose). Backups contain the data in the table above.

## Deleting your data

Swipe left on a game in the game history, or on a book in the books list, to delete it.
Settings → Data and privacy → Delete all data removes every game, exercise, profile, book,
board profile, benchmark result, setting and the screen-capture status at once. Deleting the app removes all of its data from the device.
iOS device backups (iCloud or computer) may contain the app's data until those backups are
replaced.

## Children

The app collects no personal information from anyone, including children.

## Contact

[developer name], [contact address]
