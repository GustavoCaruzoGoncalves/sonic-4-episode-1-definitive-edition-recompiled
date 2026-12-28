# Integração por plataforma

```
controles, toque, teclado ─► código da plataforma ─► glyph_pad_connected / glyph_input
glyphs.conf (style, touch) ────────────────────────► glyph_tick
                                                          │ conjunto de ícones e mapeamento
texturas do jogo ─► renderizador ─► glyph_prompt_match ─► glyph_prompt_draw ─► textura redesenhada
```

A biblioteca `runtime/common/glyphs` é a mesma nos quatro runtimes e no launcher. Ela só observa a entrada.

| | Linux | Windows | Android | Switch |
|---|---|---|---|---|
| Entrada | `cellPad.c` (SDL2), `glyph_pads.h` | `cellPad.c` (XInput), `glyph_pads.h` | `cellPad.c` (SDL2) e toque em `android_sdl_main.cpp` | `runtime/switch/controls` |
| Renderização | Vulkan e OpenGL | Vulkan e OpenGL (OpenGL não testado) | Vulkan | Vulkan |
| Sem controle | teclado | teclado | toque | toque |
| Onde escolher | launcher | launcher | launcher e tela de toque | launcher e menu do jogo |

## `glyphs.conf`

```
style=auto
touch=classic
```

É a única fonte da preferência. O launcher o grava na pasta `Config` dos seus dados e informa o caminho ao jogo pela
variável `SONIC4_GLYPHS_CONF`. No Android fica em `files/glyphs.conf`. O jogo aberto percebe a mudança em até 500 ms.

## Reconhecimento das texturas

- `prompts.inc` lista as texturas originais, pelo hash do conteúdo. É gerado por `sonic4-l10n prompts`.
- Textos traduzidos trazem um arquivo `.glyphs` ao lado do `.s4lp`; ver `docs/global-localization/CONTRACT.md`.
- Cópias do jogo alteradas por versões antigas do app Android também são reconhecidas.
- Quando o dispositivo muda, `glyph_epoch()` muda e só as texturas de botão são refeitas.

## Cuidado ao editar `cellPad.c`

`pad_host(porta)` diz qual controle está atrás de cada porta do jogo. O estado (`s_host_state`, `s_rumble`,
`s_sdl_controllers`) é indexado pelo **controle**; `s_data_fresh`, pela **porta do jogo**. Trocar um pelo outro faz o
segundo controle mudar os ícones sem comandar o jogo.
