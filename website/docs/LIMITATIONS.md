# Limitations

These come from the current server and from decisions already taken. The site does not invent a substitute.

- The API accepts device platforms `windows`, `linux` and `android` only. A visit from iOS or macOS is stored as `linux`, and the device name still says the real browser and system.
- There is no search of users by prefix. A friend is added by exact user name.
- The server has no avatars. The site draws initials.
- Presence is written by the game. The site shows what `GET /friends` returns.
- Rankings, unlocks and saves are written by the game, not by this site.
- Translations other than the original game languages were not reviewed by native speakers.
- There is no 1080p60 phone clip on the site. The previous clip was smaller and was removed.
- GitHub download counts and release notes can lag by the cache window above.
- `API_FORWARD_CLIENT_IP` is off unless the host is set up for it.
