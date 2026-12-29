# Online features

Optional. Without an account, or without a connection, the game and the launcher work as usual.

| Feature | Where |
|---|---|
| Account, profile, e-mail and password | launcher, Online page |
| Progress sync between devices, with a copy kept when two saves differ | launcher |
| Achievements on the account | launcher |
| Reviews, comments, reports | launcher |
| Leaderboards | launcher, and the original menu inside the game |

- The server is run by the project. It is not PSN, and PSN accounts are not used.
- The game files, the licence and the keys are never sent. What is sent is what you see in the profile, the save when
  sync is on, and the results of the acts when you are signed in.
- Results made while offline wait on the device and count after the server confirms them.
- Results made with Drop Dash or Peel Out on are not ranked.
- The *Contender* achievement needs a score and a time registered for every act, as in the original.
- Differences from the PlayStation Network: the *Friends* tab shows only your own result, names are cut at 16 characters, and
  without an account or a connection the game goes back to the title screen without a message.

The client is in `online-client/`, and the types shared with the server in `server/contracts/`. The server itself is
not part of this repository. A build without `SONIC4_ONLINE_API` has no online features.
