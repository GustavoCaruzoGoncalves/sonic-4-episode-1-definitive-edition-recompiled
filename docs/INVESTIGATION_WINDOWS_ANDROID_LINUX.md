# Investigação Windows / Android / Linux — Sonic 4 Episode I Recompiled

Atualizado em 2026-12-18. Investigação em andamento. AOT **não** regenerado.

## Sumário executivo

O menu Linux em 1920×1080 com `PS3RECOMP_VK_GUEST_PROGRAMS=1` funciona. Após New Game o framebuffer fica preto e `ZONE11_MAP.AMB` **não** é pedido.

**Causa raiz do desvio trial (comprovada):** o `key.edat` do título (NPD license-type **2**, content `EP0177-NPEB00153_00-SONICDL000000000`) exige a RIF key derivada do `.RAP` retail. Sem `key.edat.rifkey` (ou `PS3_RIF_KEY`), o FS devolve ciphertext; `gsTrial` permanece em DEMO e New Game carrega `BUY_SCREEN` em vez de `ZONE11`. O jogo completo está em `~/Downloads/Sonic4_EU_test.zip` + `~/Downloads/sonic4recomp.keys` — não é trial.

O launcher já documenta a correlação: `AUDIO_KEY=FAIL` ⇒ «sem som / fases pretas». Áudio da 1ª tela e New Game preto são o **mesmo** sintoma de sessão retail inválida até prova em contrário.

### Trava AOT no New Game (análise de caminho)

Numa corrida instrumentada (`/tmp/sonic4-arm/stderr.log`, **sem** `[edat] decrypted` de `key.edat`):

1. CROSS → `func_00119C5C` / cadeia `+0x228` até `func_00116B30` (carrega/libera `D_CMN_*` — só moldura, **não** segura a tela).
2. Cria a tarefa `DM_SND_BGM_PLAYER_MAIN`; o slot fica `busy=0x11069908`.
3. O loop para em `func_001195B4`: só arma o bit 0 de `+0x248` quando essa tarefa zera; com `busy≠0` nunca sai.
4. Sem esse bit, não há `[menu] mode START` / `func_000B0038` / despacho do modo 15 → `func_000C5CE0` → `ZONE11_MAP`.

Ou seja: a tela preta é **espera pelo BGM player**, não pelo diálogo CRILAYLA. Casa com a hipótese áudio↔fase e com a licença/`key.edat` a montante.

Evidência CPK após CROSS (árvore de teste **sem** rifkey):

1. `DEMO/CMN/D_CMN_WIN.AMB` + `DEMO/CMN/D_CMN_MSG_US.AMB`
2. `DEMO/BUY_SCREEN/D_BUY_SCREEN_US.AMB`
3. `G_ZONE1/MAPFAR/ZONE1_MAPFAR.AMB` + `DEMO/TITLE/D_TITLEOP.AMB`
4. streaming de `SOUND/SONICDL_SNG01.CPK` (peak=0)

Android (foto Splash Hill) e o Prepared do RecompLauncher (com `.rifkey`+`.dec`) são a referência retail.

## Ambiente

| Item | Valor |
|---|---|
| Host | Linux Mint 22.3, kernel 7.0.0-44, RTX 5060, driver 620.73.04, Plasma X11 |
| Projeto | `/home/gustavo/Documents/PS3RecompCodex/sonic4-integrated` |
| Runtime Linux | `build/linux-runtime-aot/ps3-native` |
| Dados de teste | `/tmp/s4/p/` (`EU_Retail.ELF` + `runtime_disc_root`) |
| Flag gráfica obrigatória | `PS3RECOMP_VK_GUEST_PROGRAMS=1` |

## Etapa A — Referências recuperadas

### GitHub

- `GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled`: branch `main`, último push remoto 2026-12-05 (OpenGL shader / spirv-cross). Trabalho Linux atual é local.
- `gustavomorinaga/project-vekta`: várias branches de diagnóstico Windows (`diag/fifo-fix`, `exp/windows-frame-nap`, etc.); útil como referência de pacing, não como árvore Sonic 4.

### Discos Windows montados

| Caminho | Conteúdo relevante |
|---|---|
| `/mnt/HD-2TB/PS3RecompCodex/sonic4/` | Tree Windows completo, builds `trueancestor_game_tests_20261201`, launcher dist, diagnósticos |
| `/mnt/HD-2TB/PS3RecompCodex/sonic4-recomp/build/dist/` | APKs Android (`Sonic4Recomp_Android_ARM64_*.apk`) e launchers Windows alpha |
| `/home/gustavo/Games/Recomp Library/sonic-4-episode-1-definitive-edition-recompiled/` | Pacote Windows alpha.5 (`ps3-native-module.exe` 46 MB) |
| `/mnt/Windows/S4EP1PS3Recomp/` | ZIP do jogo EU |
| Proton prefix | `~/.local/share/com.recomplauncher.app/proton/pfx/.../Prepared/` com ELF + `data.cpk` + `ps3-native-module.exe` |

Experimento `newgame_stage_20261202` no HD: frames BMP quase pretos; log mostra falha ao abrir `EU_Retail.ELF` (caminho G:\ inexistente naquela sessão). **Não** é prova de New Game funcional no Windows.

### Android — evidência de gameplay funcional

Capturas em `/mnt/HD-2TB/PS3RecompCodex/android-mcp-evidence/`:

- `mcp_screenshot.png` / `mcp_screenshot_after_tap.png`: Splash Hill Act, Sonic + HUD (score/timer/lives) + overlays touch.
- Cópia: `docs/evidence/android-splash-hill-gameplay.png`.

Isso confirma que o pipeline (fase + HUD + input) já existiu nesta família de builds.

## Etapa B — Windows no Linux (Wine/Proton)

| Passo | Resultado |
|---|---|
| Wine apt | Não instalado; `sudo` pediu senha |
| Proton 11.0 | Presente; prefix do RecompLauncher já existe |
| Execução `ps3-native-module.exe` via `wine` do Proton | Processo morto cedo (SIGKILL); stderr só stubs WineUSB/UIAutomation — sem boot PPU no log |
| Cross-compile | `tools/llvm-mingw/` e Windows SDK presentes no tree; build Windows “do zero” ainda **não** concluído nesta sessão |
| Toolchain oficial | `BUILDING.md`: clang-cl + VS2022 + `runtime/windows/build_runtime.ps1` |

**Conclusão parcial:** referência Windows via Proton ainda não reproduziu menu/New Game. Não se pode concluir paridade de runtime a partir deste boot abortado.

## Etapa C — Poco F7 / ADB Wireless

| Fato | Detalhe |
|---|---|
| Descoberta mDNS | `given_name=POCO F7`, `192.168.70.8:33123`, serviço `_adb-tls-connect._tcp` |
| `adb connect` | Falhou — TLS exige pareamento prévio |
| Porta pairing | Não anunciada (`_adb-tls-pairing` ausente; 5555 recusada) |
| Ação necessária | No telefone: Depuração sem fio → **Parear dispositivo** e informar host:porta + código |

Sem pareamento, instalação/logs no Poco F7 ficam bloqueados. APKs de referência já estão no HD-2TB.

## Etapa D — Comparação (estado atual)

| Componente | Windows/Wine | Android/Poco F7 | Linux nativo |
|---|---|---|---|
| Inicialização | Não reproduzida nesta sessão | Histórico: OK | OK até menu |
| Áudio 1ª tela | — | Histórico: OK | Falha (`peak=0`, BE float ~1e-9) |
| Menu | — | — | OK |
| New Game | — | Histórico: chega à fase | BUY_SCREEN, não ZONE11 |
| CRILAYLA D_CMN | — | — | Lidos; descompactam no host |
| Carregamento fase | — | Splash Hill evidenciado | Não observado |
| Gameplay | — | Evidência fotográfica | Não alcançada |

## Etapa E — Divergências comprovadas

### 1. New Game → BUY_SCREEN porque `key.edat` não desencriptava (retail)

Medição em `/tmp/sonic4-inv/clean4/` (binário `ps3-native.pre-spurs-parity`, `PAD_SCRIPT='12:0x0008,16:0x4000'`), **antes** do rifkey:

- Bursts CPK: `docs/evidence/cpk_bursts_after_newgame.txt` → `BUY_SCREEN`, sem `ZONE11_MAP` / `ZONE1_T`.
- ELF: `gsTrial::Init` @ `0x3174c0` (fora do AOT boot_selection) + `/key.edat`.
- `key.edat`: NPD v3, **license=2**, content `EP0177-NPEB00153_00-SONICDL000000000`.
- Log antigo: `[sceNp] DRM … key.edat` + guest klicensee registado, **sem** `[edat] decrypted` — o open seguia no ciphertext.

**Downloads (jogo completo):**

| Ficheiro | Papel |
|---|---|
| `~/Downloads/Sonic4_EU_test.zip` | PKG + `EP0177-…SONICDL….rap` |
| `~/Downloads/sonic4recomp.keys` | Inclui `RAP_KEY` / `RAP_PBOX` / `RAP_E1` / `RAP_E2` |

`rap_to_klicensee` (prep) → `klic=7f5661c02454e6155dc2c6277c29bdbd`, idêntico ao Prepared do launcher Proton. Com `key.edat.rifkey` ao lado, `edat_decrypt_file` devolve **16 bytes** plaintext (`hTU~*Q#%RXTf^I/~`) — rc=0.

Árvore `/tmp/s4/p` tinha o `.rap` em `exdata/` mas **não** o sidecar `.rifkey` (o `prepare` antigo só instalava o RAP). Corrigido em:

- `prep/src/prepare.rs` — grava `key.edat.rifkey` no prepare
- `launcher/src/runtime.rs` — regenera o sidecar no launch se faltar
- `/tmp/s4/p/.../key.edat.rifkey` + `.dec` instalados para reteste

**Reteste New Game com rifkey:** bloqueado nesta sessão por SIGKILL imediato (exit 137) em lançamentos Vulkan via agent/systemd-user — independente do rifkey. Validação de fase fica pendente de uma sessão estável (launcher GUI ou terminal do utilizador).

### 2. Áudio mudo com leitura ativa do CPK de música

- `PortStart` ocorre; mixer a ~187,5 blocos/s.
- Depois do New Game o runtime **streama** `SOUND/SONICDL_SNG01.CPK` (centenas de KiB), mas `[audio-peak] peak=0.0000`.
- Conclusão anterior mantida: amostras no porto são float BE de magnitude ~1e-9 **antes** do mixer.
- Hipótese correlacionada: CRI/SPU/`gsTrial`/init de áudio compartilham falha; não refutada.

### 3. `cellSpurs` Linux ≠ Windows/Android (endian/layout)

| Plataforma | `CellSpursAttribute` | Acesso |
|---|---|---|
| Windows / Android | `u64` + `_opaque[504]` (ABI guest) | `vm_read32` / `vm_write32` BE |
| Linux (antes desta sessão) | struct host com `nSpus` no offset 0 | `GUEST_PTR` + campos C (LE) |

Android `cellSpurs.c/h` == Windows. Linux divergia — candidato forte de regressão na migração.

**Ação feita (com backup):**

- Backup: `/tmp/sonic4-inv/backups/cellSpurs.{c,h}.linux-pre-parity`
- Binário pré: `build/linux-runtime-aot/ps3-native.pre-spurs-parity` (SHA-256 `eaabc87f…`)
- Linux `cellSpurs.c/h` alinhados a Windows/Android
- `native_stop.cpp` Linux ganhou `ps3_native_stop()` noreturn (exigido pelo Spurs STRICT)
- Binário novo: SHA-256 `db582fbae116250ea6314ea18f22a7be7b4cf51a7b4ec39725894ac6b47ee956`

**Validação:** o binário Spurs-parity ainda não completou uma sessão New Game estável nesta máquina (mortes SIGKILL precoces em alguns runs; o pré-Spurs chegou a ~40 s). Paridade Spurs **não** está certificada como correção do BUY_SCREEN/áudio.

### 4. Outras diferenças libs (amostra)

- `cellAudio.c`: Win == Android; Linux diverge (instrumentação / STRICT ownership).
- `edat.c`: Win == Android (keys file); Linux tem chaves de plataforma embutidas. DRM `sceNpDrmIsAvailable*` devolve `CELL_OK` nos dois; diferença pode aparecer na **leitura** de `key.edat` por `gsTrial`.
- `cellSaveData.c`: Linux já alinhado em AutoLoad2 (sem NODATA→OK); não explica a tela preta com save existente.

### 5. CRILAYLA

`D_CMN_WIN` (652 B) e `D_CMN_MSG_US` (30728 B) são lidos e descomprimem no host (moldura + YES/NO/OK). Não bloqueiam sozinhos a ausência de `ZONE11`; são o cromado do diálogo **antes** do BUY_SCREEN.

## Etapa F — Correção

**Aplicada (licença retail + localização dos dados):**

1. `prep` passa a escrever `USRDIR/key.edat.rifkey` (e espelho HDD) a partir do RAP.
2. Launcher, no `launch_game`, cria o sidecar se estiver ausente (RAP + `sonic4recomp.keys`).
3. Árvore de teste `/tmp/s4/p` já tem `.rifkey` + `.dec` (bytes iguais ao Prepared Proton).
4. **`cellGameContentPermit`:** deixou de criar `PS3_VFS_ROOT/game/<id>/USRDIR` vazio; usa `content_root()` (`PS3_HDD0_ROOT/game/...`), onde estão `data.cpk`/`key.edat`. O USRDIR vazio paralelo era o mesmo tipo de erro de localização Win/Android.
5. **Launcher:** deixa de apagar `PS3_GAMEDATA_ROOT`; define `Prepared/state/gamedata`.
6. **`sceNpDrmIsAvailable*`:** chama `edat_resolve` no `key.edat` (o thread `gsTrial` só fazia o check DRM e nunca abria o ficheiro).
7. **`cellFs` `/dev_hdd0`:** passa a mapear para `$PS3_HDD0_ROOT` (como `ppu_fs`/`sys_fs`). O default relativo `gamedata/dev_hdd0/` apontava para uma árvore **paralela vazia** (`state/gamedata/…` sem `game/`), enquanto o CPK real está em `state/dev_hdd0/game/…/USRDIR`. Launcher também liga `state/gamedata/dev_hdd0/game` → `../../dev_hdd0/game` e espelha `key.edat.dec` no disc USRDIR (paridade Proton).

**Estado após o fix de localização (2026-12-18 ~03:48):** `AUDIO_KEY=OK` (`0x8000CAFE02460300`), `ContentPermit` → game-data, `data.cpk`/`key.edat` abrem em `/dev_hdd0/game/NPEB00153/USRDIR/`, **sem** `BUY_SCREEN`. Depois do New Game continua `audio-peak=0` e `busy=11069908` (`DM_SND_BGM_PLAYER_MAIN`); **não** pede `ZONE11_MAP`. O apontamento do CPK no host está alinhado; a trava restante é pós-path (BGM/CRI/SPU), não USRDIR vazio.

```bash
# Com rifkey já em USRDIR — New Game deve pedir ZONE11, não BUY_SCREEN
PS3RECOMP_VK_GUEST_PROGRAMS=1 … ./ps3-native …/EU_Retail.ELF
# Grep esperado: CPK: ZONE11_MAP ; audio-peak > 0 ; busy!=11069908
```

Pendências: ADB pair Poco F7; Wine/Proton Windows; certificar Spurs/BGM **depois** do path retail.

## Binários preservados

| Arquivo | Notas |
|---|---|
| `ps3-native.pre-autoload2-2340ce73` | Título OK; AutoLoad2 antigo |
| `ps3-native.pre-fslr` | Pré FS-LR |
| `ps3-native.pre-spurs-parity` | Pré alinhamento Spurs (`eaabc87f…`) |
| `ps3-native` (atual) | Spurs-parity + `ps3_native_stop` (`db582fba…`) |

## Bloqueios externos

1. **ADB Wireless:** Poco F7 visível; falta pareamento TLS (código no telefone).
2. **Wine system:** sem `sudo` para instalar pacotes; Proton disponível mas boot Windows ainda falho.
3. **Subagentes Claude Opus:** cota semanal esgotada; retentativa com outro modelo em andamento.

## Hipótese áudio ↔ fase

| Evidência a favor | Evidência em contra / nuance |
|---|---|
| Ambos falham no Linux com menu OK | BUY_SCREEN é um desvio de **fluxo de jogo**, não só “áudio quebrado” |
| Song CPK é lido após New Game com peak 0 | Fase nem é pedida — falha anterior ao stage walker |
| CRI/SPU/Spurs/edat/trial compartilham stack de init | Spurs-parity ainda não provou cura conjunta |

**Status:** correlacionados via inicialização/CRI/trial até prova em contrário; a correção alvo é recuperar o fluxo retail (fase), não mascarar o framebuffer.

## Apêndice — comando de reprodução Linux

```bash
export DISPLAY=:0 PS3_VERBOSE=0 \
  PS3_VFS_ROOT=/tmp/s4/p/runtime_disc_root \
  PS3_HDD0_ROOT=/tmp/s4/p/state/dev_hdd0 \
  PS3_GAMEDATA_ROOT=/tmp/s4/p/state/gamedata \
  PS3_VIDEO_RES=1080p \
  PS3RECOMP_GRAPHICS_BACKEND=vulkan \
  PS3RECOMP_VK_WINDOW=1 PS3RECOMP_VK_WIDTH=1920 PS3RECOMP_VK_HEIGHT=1080 \
  PS3RECOMP_VK_GUEST_PROGRAMS=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5=1 \
  PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7=1 \
  PAD_SCRIPT='12:0x0008,16:0x4000' \
  FS_READ_ALL=1 PS3_FSLOG_READS=3 \
  PS3_STDIO_UNBUFFERED=1
# Evitar pkill -f no caminho do binário (mata o próprio shell de teste).
./build/linux-runtime-aot/ps3-native /tmp/s4/p/self/EU_Retail.ELF
```
