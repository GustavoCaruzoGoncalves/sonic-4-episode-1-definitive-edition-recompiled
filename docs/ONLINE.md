# Online features

Optional. Without an account, or without a connection, the game and the launcher work as usual.

| Feature | Where |
|---|---|
| Account, profile, e-mail and password | launcher, and the title screen of the game |
| Several accounts on one device | launcher and title screen (Windows, Linux, Android) |
| Friends: requests, who is playing and which act, for how long | launcher and title screen |
| Several games on one account | launcher and title screen |
| Progress sync between devices, with a copy kept when two saves differ | launcher and game |
| Achievements on the account | launcher and game |
| Reviews, comments, reports | launcher |
| Leaderboards, everyone or friends | launcher, and the original menu inside the game |

## Accounts inside the game

The title screen shows who is playing. Triangle (or the button drawn beside the name) opens the account window: sign in, create an
account, switch, friends, profile, security and saved games. A field is written with a keyboard, with the keyboard of the phone or the
console, or with the buttons. Signing in there signs the launcher in as well, and the other way round. Opening Leaderboards without an
account opens the same window. In a build without a server it has the saved games only.

- **Windows, Linux and Android:** each account has a save and achievements of its own. The first account that signs in keeps the save that
  was already there. Removing an account from the device leaves its save there for when it returns.
- **Nintendo Switch:** the account follows the console's user, asked for when the launcher opens. Each user has a save, achievements and
  an online account. The first time, the launcher asks whose the existing progress is. To change account, change user.
- **Saved games:** *Start a new game* keeps the current one. Achievements, rankings and statistics count all the games of the account.
  An achievement already on the account is not given again.

## Friends and privacy

Two players are friends when one accepts the request of the other. An account needs a confirmed e-mail to send one. Up to 100 friends.

Friends can see: that you are online, the act you are in, for how long, and when you last played. Each of the four can be turned off,
and so can new requests (*Friends → What friends see*). With the first one off, your friends see you as offline. Nobody else sees any of it. The act is
sent while you play signed in, about once a minute, and only the latest one is kept: there is no history. A blocked player cannot send
requests and is not told.

## Notes

- The server is run by the project. It is not PSN, and PSN accounts are not used.
- The game files, the licence and the keys are never sent. What is sent is what you see in the profile, the save when
  sync is on, and the results of the acts when you are signed in.
- Results made while offline wait on the device and count after the server confirms them.
- Results made with Drop Dash or Peel Out on are not ranked.
- The *Contender* achievement needs a score and a time registered for every act, as in the original.
- Differences from the PlayStation Network: names are cut at 16 characters, and
  without a connection the game goes back to the title screen without a message.

The client is in `online-client/`, and the types shared with the server in `server/contracts/`. The server has its
own repository, [sonic4-online-server](https://github.com/GustavoCaruzoGoncalves/sonic4-online-server): there you can read
what is kept about you, or run one of your own. A build without `SONIC4_ONLINE_API` has no online features.
