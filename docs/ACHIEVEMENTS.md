# Conquistas — Sonic 4 Episode I Recompiled

O sistema de conquistas usa o pacote original de troféus do jogo
(`PS3_GAME/TROPDIR/NPWR00954_00/TROPHY.TRP`) e o HLE `sceNpTrophy`.
O jogo continua a decidir cada desbloqueio; o runtime só registra,
persiste e mostra a notificação.

## Pacote original

O arquivo `TROPHY.TRP` é um contentor com magic `0xDCA24D00`, versão 1 e
entradas de 64 bytes (`name[32]`, offset `u64` big-endian, size `u64`
big-endian). Os metadados estão em XML (`TROPCONF.SFM` e `TROP*.SFM`).
As condições de desbloqueio não estão no pacote: o próprio jogo chama
`sceNpTrophyUnlockTrophy`.

Sonic 4 Episode I tem 12 troféus (IDs 000–011): 8 bronze, 3 prata e 1 ouro.
Não há troféu de platina (`pid="-1"` em todas as entradas).

## Persistência

Os desbloqueios ficam em `Prepared/state/gamedata/trophies/`:

- `NPWR00954.json` — formato legado `{ "trophies": [ { "id", "timestamp" } ] }`
- `NPWR00954.achievements.json` — formato versão 1, com origem e metadados de sincronização

No Android o mesmo conteúdo fica em `files/gamedata/trophies/`.
Os saves do jogo não são alterados.

## RetroAchievements

O título de PlayStation 3 existe no catálogo como jogo **42286**, mas o
conjunto ainda não tem conquistas. A versão Wii (jogo 4040) tem 34
conquistas e **não** é mapeada para os troféus de PS3.

O launcher pode ligar uma conta pelo Connect API (`login2`) e guardar só
usuário e token. Desbloqueios locais não são enviados ao RetroAchievements
enquanto o conjunto de PS3 estiver vazio.

As chamadas de rede do RetroAchievements no launcher rodam em thread de
segundo plano (`std::thread` + `mpsc::Receiver`), evitando travar a UI.

## Notificação in-game e correção do `??`

O problema visual `SONIC 4 ?? EPISODE I` acontecia porque `trophy_overlay.c`
passava a string UTF-8 `"SONIC 4  ·  EPISODE I"` (`0xC2 0xB7`, dois bytes)
para um renderizador antigo de fonte ASCII de byte único, que convertia cada
byte `> 126` em `?`. A função `ascii_fold()` também degradava caracteres
Latin-1/pontuação (`¡`, `’`, `ß`, `—`) e transformava japonês (CJK) em
`??????`.

Correções aplicadas nos 3 runtimes (`linux`, `windows`, `android`):

- Decodificador UTF-8 seguro (`utf8_next`) e tabela de glifos 8×8 estendida
  para Latin-1 completo (`À–ÿ`, `ß`, `¡`, `¿`) e pontuação tipográfica
  (`·`, `—`, `’`, `“”`, `•`, `…`).
- Fallback em inglês (`name_en` / `detail_en`) **apenas** na notificação
  in-game para scripts não latinos (como japonês), preservando UTF-8 intacto
  no parser, persistência e launcher (desktop carrega `NotoSansCJK` / fontes
  CJK do Windows).
- Decodificação de entidades XML (`decode_xml_entities`) em `trophy_pack.c`,
  `launcher/src/trophies.rs` (o mesmo código no desktop e no Android).
- Correção do blit em `rsx_vulkan_backend.c` (`srcOffsets[1]` = `(W, H)` em
  vez de `(dw, dh)`) e escala proporcional em `rsx_vulkan_backend.c` e
  `rsx_opengl_backend.c`, mantendo aspecto correto em telas menores.
- Visual alinhado ao tema Sonic 4 (card azul-marinho em gradiente, faixa e
  badge metálico por categoria, speed streaks, shimmer sweep, ícone `240×240`
  com reamostragem bilinear, descrição em até 2 linhas com quebra por palavra
  e badge `+N MORE` para fila simultânea).

## Android (Moto G42 / Snapdragon 680 / Adreno 610)

- A tela de conquistas do Android é a do desktop (`launcher/src/ui/achievements.rs`),
  em uma ou mais colunas conforme a largura e dentro das áreas seguras da tela.
- `launcher/src/trophies.rs` preserva `.corrupt.bak` e recupera de `.bak` quando o JSON
  principal está corrompido.
