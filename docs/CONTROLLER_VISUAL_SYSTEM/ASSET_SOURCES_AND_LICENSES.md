# Origem e licença das imagens

| Recurso | Autor | Licença | Uso | Origem |
|---|---|---|---|---|
| Free Controllers & Keyboard Prompts | Nicolae (Xelu) Berbece | CC0 1.0 | quase todos os ícones | thoseawesomeguys.com/prompts, zip com sha256 `2848fd4259437a6f594f81ff8d8d7a1f922397c7e9da163b2535aa82ae1df037` |
| Xelu_prompts_SVG, exportações de 256 px | haaldor, a partir do Xelu | CC0 1.0 | botões de toque e ícones grandes | github.com/haaldor/Xelu_prompts_SVG, commit `9b8c47f76882dc79f9c30e8bc6e10b337baf575e` |
| Input Prompts 1.5A | Kenney | CC0 1.0 | SL e SR | kenney.nl, pelo espelho Maaack/Kenney-Input-Prompts, commit `68c6f1b4f08d23d966d8ba92eb058cb15cdd54f6` |
| Lista de controles do SDL 2.32.8 | Valve Corporation | zlib | tabela de aparelhos, sem imagens | `src/joystick/controller_list.h` |
| Ícones do design clássico | este projeto | a do projeto | botões de toque clássicos | `android/app/src/main/res` |
| Pontos do genérico e silhuetas dos controles | este projeto | a do projeto | conjunto genérico e ilustrações | desenhados por `scripts/gen_controller_glyphs.py` |

Originais e textos de licença: `assets/controller-glyphs/source/`. Textos distribuídos com o jogo:
`licenses/controller-glyphs-CC0.txt` e `licenses/controller-list-Valve-zlib.txt`. Créditos: `THIRD_PARTY_NOTICES.md`.

- Avaliado e não usado: ES-Alexander/Controller-Prompts (commit `122822a64ffddcd038753b9023d0620384b3463a`).
- A CC0 libera direitos autorais, não marcas. Nomes e símbolos de Nintendo, Microsoft e Sony pertencem às empresas e
  aparecem só para indicar qual botão apertar. O projeto não é afiliado a elas.

## Refazer os arquivos

```sh
python3 scripts/gen_controller_glyphs.py            # ícones e botões de toque
python3 scripts/gen_controller_devices.py CAMINHO/controller_list.h
```

Rodar o gerador de novo produz um `glyph_pack.inc` idêntico, byte a byte.
