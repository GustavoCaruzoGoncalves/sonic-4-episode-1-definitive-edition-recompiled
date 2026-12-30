import "server-only";
import names from "@/content/achievements.json";
import de from "@/content/de";
import en, { type Content } from "@/content/en";
import es from "@/content/es";
import fr from "@/content/fr";
import it from "@/content/it";
import ja from "@/content/ja";
import ko from "@/content/ko";
import nl from "@/content/nl";
import pl from "@/content/pl";
import ptBR from "@/content/pt-BR";
import ptPT from "@/content/pt-PT";
import ru from "@/content/ru";
import tr from "@/content/tr";
import uk from "@/content/uk";
import zhCN from "@/content/zh-CN";
import zhTW from "@/content/zh-TW";
import docsDe from "@/content/docs/de";
import docsEn, { type Docs } from "@/content/docs/en";
import docsEs from "@/content/docs/es";
import docsFr from "@/content/docs/fr";
import docsIt from "@/content/docs/it";
import docsJa from "@/content/docs/ja";
import docsKo from "@/content/docs/ko";
import docsNl from "@/content/docs/nl";
import docsPl from "@/content/docs/pl";
import docsPtBR from "@/content/docs/pt-BR";
import docsPtPT from "@/content/docs/pt-PT";
import docsRu from "@/content/docs/ru";
import docsTr from "@/content/docs/tr";
import docsUk from "@/content/docs/uk";
import docsZhCN from "@/content/docs/zh-CN";
import docsZhTW from "@/content/docs/zh-TW";
import { href, type Lang } from "./i18n";

const texts: Record<Lang, Content> = {
  en, "pt-BR": ptBR, "pt-PT": ptPT, es, fr, de, it, nl, pl, tr, ru, uk, ja, ko, "zh-CN": zhCN, "zh-TW": zhTW,
};
const guides: Record<Lang, Docs> = {
  en: docsEn, "pt-BR": docsPtBR, "pt-PT": docsPtPT, es: docsEs, fr: docsFr, de: docsDe, it: docsIt, nl: docsNl,
  pl: docsPl, tr: docsTr, ru: docsRu, uk: docsUk, ja: docsJa, ko: docsKo, "zh-CN": docsZhCN, "zh-TW": docsZhTW,
};
export const content = (lang: Lang): Content => texts[lang];
/** Name and condition of each achievement, as the game and the launcher write them. */
export const achievements = (lang: Lang): string[][] => names[lang];

/** The guides, with the links between pages in the reader's language. */
export function docs(lang: Lang): Docs {
  const d = guides[lang];
  const own = <T extends { body: string }>(g: T): T => ({ ...g, body: g.body.replace(/\]\((\/[^)\s]*)/g, (_, path: string) => `](${href(lang, path)}`) });
  return { ...d, guides: d.guides.map(own), legal: own(d.legal), privacy: own(d.privacy) };
}
