# Paridade Windows / Linux — Sonic 4 Episode I

Atualizado em 2026-12-18. O AOT não foi regenerado.

## AutoLoad2

O Windows e o Android devolvem o resultado de `savedata_execute` em `cellSaveDataAutoLoad2`. O Linux convertia `CELL_SAVEDATA_ERROR_NODATA` em `CELL_OK`. O chamador do Sonic separa zero de qualquer outro código, então essa troca informa um load que não leu arquivo. O Linux agora devolve o código original, como as outras duas plataformas. `cellSaveDataAutoLoad` (variante antiga, usada pelo flOw) continua com o retorno de compatibilidade.

O binário que já apresentava o título está preservado em `ps3-native.pre-autoload2-2340ce73` (SHA-256 `2340ce7384ea9bb974920ac50ddd627afec1f0afcaeac79359f1c53197b162a2`) e na cópia do launcher. O binário atual, que também tem os contadores de `sink_end` e o log de `func_000B0038`, é `e0d78ac7edd65ebf45e602611934dd1931e9ea8643d246545804652309501cb5`.

## New Game, medido no framebuffer

`PS3RECOMP_VK_DUMP` lê o alvo, não a janela. Com o menu aberto (New Game em destaque, `/tmp/sonic4-ng3/menu.png`) o CROSS deixa o alvo preto (`/tmp/sonic4-ng3/after2.png`) e `draws` fica em 2. As leituras novas depois desse CROSS são só `D_CMN_WIN.AMB` e `D_CMN_MSG_US.AMB`, ambos CRILAYLA. A geometria da fase não é solicitada. O total de 21 657 300 bytes era o limite de 50 linhas do log, não o fim do `data.cpk`.

O caminho gráfico do título é o draw engine, ligado por `PS3RECOMP_VK_GUEST_PROGRAMS=1`. Sem essa variável o mesmo binário sobe no caminho vtable.

O motor não descarta o quadro. No preto, `sink_end` é chamado 240 vezes a cada 120 quadros e as 240 rodam. O passe é um draw sem textura, com blend, no alvo `0x02A50000`, e o blit dessa superfície para o display. Os dois CRILAYLA são a moldura e os textos OK/YES/NO da janela comum, lidos pelo worker CriFs (`func_0020FAB8`). A função que enumeraria `ZONE11_MAP.AMB` (`func_00052640`, chamada só por `func_000AF1BC`) não entra. `func_000B0038` e `func_000C5CE0`, que armam esse OPD, também não entram. Perfil novo e perfil com save ficam no mesmo preto.

## Áudio

Inalterado: o porto chega ao `cellAudio` com float big-endian de magnitude ~1e-9. O Windows lê o mesmo formato. O pico 0 nasce antes do mixer.

---

Atualizado em 2026-12-18. O binário da sessão anterior é `build/linux-runtime-aot/ps3-native.pre-autoload2-2340ce73`, SHA-256 `2340ce7384ea9bb974920ac50ddd627afec1f0afcaeac79359f1c53197b162a2`.

## New Game e áudio, medidos de novo

A tela de título em 1920×1080 continua sendo desenhada (`/tmp/sonic4-play/t14.png`). Depois do CROSS a janela fica preta (`t30.png`, uma cor), os draws caem para 2 e o `data.cpk` para em 21 657 300 bytes. O present segue.

O anel do `cellAudio` contém float big-endian de magnitude ~1e-9 (1024 de 2048 palavras com expoente plausível). O Windows também interpreta o porto como float big-endian. O pico 0 nasce antes do mixer. `ppu_memset_coherent` no clear do anel não produz amostra audível.

Dois HLE que o Windows já tinha e o Linux respondia com `CELL_OK` vazio agora estão implementados: `cellRescVideoOutResolutionId2RescBufferMode` (`0xD1CA0503`, modo 8 para 1080p) e `cellRescSetWaitFlip` (`0x0D3C22CE`). A fonte RESC é registrada como display buffer. Isso devolveu a apresentação; não destravou a fase nem o áudio.

## Relógio do jogo

A versão Windows, com `PS3_NATIVE_STRICT`, não publica o próximo fence quando o jogo gira lendo o registrador de referência. Só acorda a thread de vídeo. O drain do FIFO e o flip acontecem na borda de 60000/1001 Hz.

O Linux fazia as duas coisas que o comentário do Windows descreve como a causa de jogo acelerado:

- `cellGcm_ref_on_poll` publicava um fence a cada 200 µs.
- `launcher.cpp` drenava o FIFO em todo o poll de 4 ms e ainda apresentava um quadro quando não havia flip.

O Linux agora segue a regra strict no poll e espera a borda de 16,683 ms. Um kick entre bordas drena o FIFO só se não houver flip pendente.

Medição em `/tmp/sonic4-pace2/stderr.log` e `/tmp/sonic4-1080/stderr.log`: as linhas `[video] edges=` sobem de 60 em 60, e o tempo de parede do processo acompanha `edges/59.94`. O mixer de áudio entrega 375 blocos a cada 2 s, que é a taxa do PS3 (187,5 blocos/s).

## Tela depois do logo

Em janela 1280×720 o alvo Vulkan nasce 1280×720. O logo da Sonic Team aparece. A cena seguinte cria superfície 1920×1080 e a janela fica preta.

Em janela 1920×1080 o alvo nasce 1920×1080. O logo passa e o jogo desenha o aviso real de autosave: “This game supports autosave…”. Captura: `docs/evidence/vulkan-autosave-dialog.png`.

Depois de Enter/Z naquela janela, a apresentação continua a 60 Hz e a imagem fica preta. Não houve erro de abertura de `data.cpk`. O `cellSaveData` AutoLoad2 ainda recebe `funcStat` com `-4` numa instalação sem save e devolve `CELL_OK`, o mesmo atalho que o Windows usa para o primeiro boot. Esse retorno não impede o aviso de autosave.

## Áudio

O dispositivo SDL abre em PulseAudio, 48000 Hz, estéreo, 256 samples. O relógio do mixer está certo. O pico misturado fica em 0. O primeiro bloco “não zero” do anel foi:

`raw=99E763AF D7DA062F` → floats big-endian ≈ 0.

Isso não é PCM do jogo. O CRI/SPU não está entregando amostras float no porto do `cellAudio`. Abrir o dispositivo não é áudio audível.

## Controles

O runtime SDL abriu `Zikway HID gamepad` na porta 0 (`/dev/input/js0` e `event22` são legíveis por este usuário). O launcher deixou de depender só de XInput: no Linux ele lê `/dev/input/js*` com o layout de gamepad do kernel. A tela de áudio e controles mostra o nome lido de `/sys/class/input/jsN/device/name`. Não houve teste de botão dentro de uma fase.

## Configurações e MangoHud

`PS3RECOMP_VK_FPS` passou a seguir a opção de log de FPS, em vez de ficar fixo em 0. `RSX_VK_PRESENT_MODE` (fifo, mailbox, immediate) é lido pelo swapchain Vulkan, com FIFO se o modo pedido não existir. O log desta sessão registrou `present mode fifo`.

No Linux, a página de gráficos tem **Mostrar MangoHud**. Ligado, o processo do jogo recebe `MANGOHUD=1` e `LD_PRELOAD=/usr/$LIB/mangohud/libMangoHud.so`, então o PID que o launcher acompanha continua sendo o jogo. Desligado, `MANGOHUD` é removido do ambiente desse processo. O overlay em si ainda não foi fotografado.

## OpenGL

O backend RSX OpenGL deste pin é o arquivo Windows com WGL. O binário Linux recusa `PS3RECOMP_GRAPHICS_BACKEND=opengl` e não abre Vulkan no lugar. Não há renderização OpenGL do jogo.

## O que o Windows tem e este pin Linux ainda não reproduz

- Relógio `cellGcmVideoNext` / `cellGcmVideoTick` ligado ao timebase do PPU. O launcher usa o mesmo período, mas a função ainda não está neste `cellGcmSys.c`.
- Backend de áudio WASAPI. O Linux mistura por SDL/Pulse. A taxa está certa; as amostras do jogo não chegam.
- `rsx_opengl_backend.c`.


## New Game e a voz de BGM

Medido no Linux em 2026-12-18. O Windows não foi executado nesta sessão, então não há número novo de pico para comparar.

O New Game fica preto porque a tarefa `DM_SND_BGM_PLAYER_MAIN` não termina. A voz 1 permanece em `0x80000001`: o bit 31 é gravado por `func_00107D60` e o bit 1, que `func_001081D0` exige, não é gravado. As funções que gravariam esse bit não entram. Enquanto a tarefa vive, `func_001195B4` não arma a fase e `ZONE11_MAP.AMB` não é lido. O áudio no porto continua com pico 0. O detalhe está em `docs/SONIC4_BGM_INITIALIZATION_FIX.md` e em `docs/CURSOR_CONTINUATION.md`.
