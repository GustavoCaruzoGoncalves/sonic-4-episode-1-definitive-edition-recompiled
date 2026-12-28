# Contrato de idioma: launcher → jogo

O idioma escolhido no launcher é a **única** configuração de idioma. O launcher a transforma em cinco variáveis de ambiente a cada início do jogo. O runtime lê essas variáveis uma vez e nunca escolhe idioma sozinho.

## Variáveis

| Variável | Conteúdo | Lida por |
|---|---|---|
| `SONIC4_LANG` | Código do launcher (`pt-BR`, `ja`, `uk`…) | `sceNpTrophy.c` |
| `PS3_LANG` | Idioma oficial usado como base (`en ja fr es de it`) | `cellSysutil.c`: é o idioma que o jogo pensa que o console tem |
| `SONIC4_L10N_PATCH` | Arquivo com as texturas redesenhadas. Ausente em en, fr, de, it e es | `s4_l10n_overlay.h` |
| `SONIC4_L10N_TEXT` | Textos desenhados pelo runtime, um por linha: `identificador<TAB>texto` | `trophy_text.h` |
| `SONIC4_FONT` | Um arquivo de fonte com todos os caracteres do idioma | `trophy_text.h` |

`SONIC4_TROPHY_SUPPLEMENTARY` continua apontando para os nomes e descrições das conquistas nos idiomas que o pacote original não tem. `SONIC4_TROPHY_LANG` só vale quando `SONIC4_LANG` não existe (launcher antigo).

No desktop elas vão no ambiente do processo do jogo. No Android vão em `files/bench.env`, que o launcher reescreve a cada início (linhas de até 511 bytes).

## Uso pelo launcher

```rust
for k in sonic4_l10n::ENVIRONMENT { cmd.env_remove(k); }          // nada herdado
match sonic4_l10n::prepare(&data_cpk, &language, &cache_dir) {
    Ok(p) => cmd.envs(p.env),                                     // p.note vai para o log
    Err(e) => cmd.envs(sonic4_l10n::fallback(&language, &cache)), // e: avisar o usuário
};
```

`prepare` leva cerca de meio segundo na primeira vez de cada idioma e reaproveita o resultado depois. Ele refaz os arquivos quando mudam o `data.cpk`, os catálogos, as fontes ou o código.

Se `prepare` falhar, o jogo ainda abre: os menus aparecem no idioma de `fallback_language` (japonês oficial para ja, inglês para os demais idiomas redesenhados), as conquistas continuam no idioma escolhido e o launcher mostra um aviso com o motivo (`runtime.l10n_failed`). A queda para outro idioma nunca é silenciosa.

Os arquivos preparados ficam em `Games/<id>/Cache/l10n/` e podem ser apagados a qualquer momento.

## Base de cada idioma

| Idioma | Base (`PS3_LANG`) | Texturas redesenhadas |
|---|---|---|
| en, fr, de, it, es | o próprio | nenhuma: a versão oficial está completa |
| ja | ja | só o que a versão japonesa deixou em inglês |
| pt-BR, pt-PT, ru, uk, pl, zh-CN, zh-TW | es | todas |
| nl, tr, ko | de | todas |

A base define a ordem das palavras na tela de resultado: "SONIC / passou / ato" na espanhola, "ato / concluído" na alemã.

## Arquivo `.s4lp`

Little endian. O `data.cpk` nunca é alterado: o runtime sobrepõe estes trechos aos bytes lidos, na memória.

| Posição | Campo |
|---|---|
| 0 | `S4LP0001` |
| 8 | u64 tamanho do `data.cpk` |
| 16, 24, 32 | u64 posição, tamanho e FNV-1a do índice original do `data.cpk` |
| 40 | idioma, 16 bytes |
| 56 | u32 número de trechos, u32 zero |
| 64 | por trecho: u64 posição no `data.cpk`, u64 tamanho, u64 posição neste arquivo; em ordem e sem sobreposição |

## Arquivo `.glyphs`

Texto ao lado do `.s4lp`, com o mesmo nome (`pt-BR.glyphs`), gerado na mesma etapa. Diz quais texturas
redesenhadas têm botões e onde eles estão, para o jogo trocar os ícones pelo controle em uso. Uma linha por
textura: o hash do conteúdo, o tamanho e os retângulos com o botão de cada um. Quem lê é `glyph_prompts_load`
(`runtime/common/glyphs/glyph_prompts.c`); quem escreve é `l10n/src/glyphs.rs`. Se o arquivo faltar, os textos
traduzidos ficam com os botões do PS3 e o resto do jogo continua trocando. O launcher refaz os dois quando só o
`.s4lp` existe.

## Quando algo falha

| Situação | Resultado |
|---|---|
| `prepare` falha | Menus no idioma de `fallback_language`; o launcher registra e mostra o motivo |
| `.s4lp` danificado ou feito para outro `data.cpk` | Ignorado por inteiro: textos da base, `[l10n] ERROR` no log do jogo |
| Texto ausente | Nomeado no log (`[l10n] missing text: …`) e na matriz de cobertura |
| Caractere sem glifo na notificação | `[l10n] no glyph for U+…`; nome e descrição passam juntos para o inglês |
