/** Public facts about the project. Everything here is visible to visitors. */
export const REPO = "GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled";
export const REPO_URL = `https://github.com/${REPO}`;
export const SERVER_REPO_URL = "https://github.com/GustavoCaruzoGoncalves/sonic4-online-server";
export const DEVELOPER_URL = "https://github.com/GustavoCaruzoGoncalves";
export const DEVELOPER = "Gustavo Caruzo Gonçalves";
export const DISCORD_URL = "https://discord.gg/qnPu3VTdqx";
export const RECOMPLAUNCHER_URL =
  "https://recomplauncher.com/game/sonic-4-episode-1-definitive-edition-recompiled";
export const PS3RECOMP_URL = "https://github.com/sp00nznet/ps3recomp";
export const GAME = "sonic4-ep1";
export const doc = (path: string) => `${REPO_URL}/blob/main/${path}`;
export const siteUrl = () => (process.env.SITE_URL || "http://localhost:3000").replace(/\/$/, "");
