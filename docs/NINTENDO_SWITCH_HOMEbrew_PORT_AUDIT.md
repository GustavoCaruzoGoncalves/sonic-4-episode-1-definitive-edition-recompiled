# Port para Nintendo Switch (homebrew): relatório de viabilidade

Data: 25/12/2026, atualizado após o teste no console. No cartão SD, este trabalho criou só a
pasta `switch/sonic4-probe`. Nenhum arquivo das plataformas existentes foi modificado.

Cada afirmação importante traz uma marca:

- **[Testado]**: executado ou medido para este relatório, no PC ou, quando indicado, no console.
- **[Comprovado]**: lido no código ou na documentação da fonte citada. Resultados de outros
  projetos são os que os autores publicaram; não os reproduzi.
- **[Hipótese]**: conclusão minha, ainda sem teste.

## Resumo

**O port é viável com a arquitetura atual, e o maior risco é a CPU.**

| Pergunta | Resposta | Base |
|---|---|---|
| O código AOT serve? | Sim. Unidades PPU e o programa SPU compilam para o Switch sem alteração | [Testado] |
| O runtime serve? | 125 de 185 arquivos compilam sem mudança; com três cabeçalhos, 170. Restam 15 | [Testado] |
| O renderer Vulkan serve? | Muito provavelmente. Existe driver Vulkan (NVK) para homebrew, e o nosso backend pede só Vulkan 1.0 e swapchain | [Comprovado] / [Hipótese] |
| A memória basta? | Sim, em modo aplicação. O jogo tocou 437 MiB de memória emulada | [Testado] no PC |
| Roda a 60 FPS sem overclock? | Incerto. Nos trechos pesados, provavelmente não sem mais otimização | [Hipótese] |

Recomendação: novo alvo `switch`, derivado do runtime de **Android**, com o renderer
**Vulkan sobre NVK** e uma camada de plataforma própria sobre libnx. O preparo do jogo
continua no PC.

## 1. Informações do console

O que o USB mostra **[Testado]**:

| Item | Valor |
|---|---|
| Dispositivo | `057e:2000`, "Nintendo Switch" |
| Interfaces | Uma, HID, com um endpoint de 1 byte |
| Discos, portas seriais, MTP | Nenhum |

Nesse modo o USB não dá acesso a arquivos. Com o DBI em modo MTP, o cartão SD fica acessível.

O protótipo informou **[Testado no console]**:

| Item | Valor |
|---|---|
| Modelo | Switch V1 (Erista) |
| Firmware | 22.5.0 |
| Atmosphère | 1.11.2, em emuMMC |
| Modo de abertura | Aplicação, por atalho na tela inicial criado por você no Sphaira |
| Memória do processo | 3189 MiB |
| CPU | Cerca de 1020 MHz, núcleos 0 a 2, modo portátil |
| Versão do Hekate | Não verificada; não é necessária |

Hardware de referência do Switch original **[Comprovado]**: Tegra X1, CPU Cortex-A57 de 64
bits e GPU Maxwell GM20B. Um aplicativo recebe os núcleos 0 a 2. Em clocks normais, a CPU
fica em 1020 MHz. A GPU usa 307,2 a 460,8 MHz no portátil e 768 MHz no dock.

## 2. Ambiente homebrew

- **Atmosphère 1.11.2** (16/06/2026) é a primeira versão com suporte ao 22.5.0. A mais nova é a
  1.12.3. **Não é preciso atualizar nada para este projeto.** [Comprovado]
- O firmware 22.0.0 mudou o encerramento de aplicativos e quebrou homebrew. O Atmosphère
  1.11.0 e posteriores trazem uma correção de compatibilidade. [Comprovado]
- **O modo de abertura importa.** Pelo álbum (modo applet) há cerca de 442 MB. Segurando
  **R** ao abrir um jogo instalado (modo aplicação), cerca de 3,2 GB. O port exige o segundo.
  [Comprovado]

## 3. Ferramentas

| Ferramenta | Situação |
|---|---|
| devkitA64 (GCC 15.2.0), libnx, switch-tools, SDL2 2.28.5, deko3d | Imagem oficial `devkitpro/devkita64` de 19/02/2026, extraída fora do projeto. Gera NRO [Testado] |
| Clang 19 do Android NDK, já instalado | Compila o AOT para o Switch com os cabeçalhos do devkitA64 [Testado] |
| nxlink | Incluído no devkitPro; envia o NRO pela rede e devolve o log |
| Docker ou Podman | Não instalados; necessários para compilar o driver NVK pelo caminho documentado |
| Rust `aarch64-nintendo-switch-freestanding` | Tier 3, sem `std` pronta [Comprovado] |

### O que a libnx oferece

| Área | Recurso | Suficiente? |
|---|---|---|
| Threads, mutex, condvar, semáforos | pthread do newlib sobre a libnx | Sim, com poucas lacunas |
| Memória | Heap, `virtmem*`, `svcCreateCodeMemory`, `svcMapMemory` | Sim; não existe `mmap` |
| Controles e vibração | `pad*`, `hid*` | Sim |
| Áudio | `audout`, `audren` | Sim |
| Arquivos | `sdmc:/` e RomFS pela stdio | Sim |
| Tela | `NWindow`; imagem por framebuffer, deko3d ou Mesa | Sim |
| Ciclo de vida | `appletMainLoop`, eventos de foco e dock | Sim |
| Falhas | `__libnx_exception_handler` | Para relatório de erro; não substitui `sigaction` |

Ausentes no toolchain **[Testado]**: `sigaction`, `pthread_kill`, `pthread_mutex_timedlock`,
`clock_nanosleep`, `sysconf`, `getpagesize`, `timegm`, `mmap`, `dlopen`.

## 4. Projetos semelhantes

| Projeto | Tipo | Gráficos | Compilação | Atividade |
|---|---|---|---|---|
| [WindWakerHDNX](https://github.com/NotARanger97/WindWakerHDNX) | Recompilação PowerPC (Wii U) | Vulkan, NVK | devkitA64; código do jogo também com Clang | 10/2026 |
| [UnleashedRecomp-NX](https://github.com/ChanseyIsTheBest/UnleashedRecomp-NX) | Recompilação PowerPC (Xbox 360) | Vulkan, NVK | devkitA64, com PGO e LTO | 10/2026 |
| [DK64Recomp-NX](https://github.com/Trinalord777/DK64Recomp-NX) | Recompilação N64 | OpenGL (GLideN64) | devkitA64, SDL2 | 10/2026 |
| [BM64Switch](https://github.com/paulodiasred/BM64Switch) | Recompilação N64 | OpenGL (libultraship) | devkitA64 | 10/2026 |
| [vpnx](https://github.com/RumaTeam/vpnx) | Pinball, com SDL3 e bgfx | OpenGL ES ou Vulkan | devkitA64 | 10/2026 |
| [Cemu-nx](https://github.com/NaGaa95/Cemu-nx) | Emulador | Vulkan, NVK | não examinado | 12/2026 |
| [Homebrodot](https://github.com/Homebrodot/Godot) | Engine Godot | não examinado | não examinado | Parado desde 09/2024 |

### Detalhes dos dois mais próximos

| | WindWakerHDNX | UnleashedRecomp-NX |
|---|---|---|
| Controles | HID da libnx | HID da libnx |
| Memória do jogo | Janela de 4 GiB; só as regiões usadas são mapeadas | Igual, com mapeamento conforme o uso |
| Áudio | `audout` direto, 48 kHz | `audout` direto; o áudio da SDL falhava com CPU cheia |
| Recursos | Pasta ou `.wua` no cartão | Arquivos no cartão |
| Pacote e início | NRO pelo Homebrew Menu, modo aplicação | NRO em `sdmc:/switch/` |
| Desempenho publicado | 30 FPS, **mas com CPU a 1785 MHz**. "Clocks normais não bastam" | 51 a 53,6 FPS a 1020 MHz, em 858x482 e com a GPU no máximo |
| Limitações | Pausas ao compilar shaders | Quatro otimizações de vídeo derrubaram a GPU e ficaram desligadas |

Lições que valem para nós:

1. A janela de 4 GiB e o Vulkan já funcionam no Horizon em recompilações de PowerPC.
2. A CPU a 1020 MHz é o limite recorrente.
3. Memória mapeada por `svcCreateCodeMemory` não pode ser lida direto pela GPU. Nosso
   renderer já copia os vértices, então isso não impede o início.
4. Shaders precisam de cache no cartão e compilação em segundo plano. Já temos os dois.

## 5. Bibliotecas e toolchains

| Opção | A favor | Contra | Decisão |
|---|---|---|---|
| devkitA64 + libnx | Padrão da comunidade, mantido | Só GCC | **Base do port** |
| Clang só para o AOT | Mantém as otimizações do Android (`preserve_all` só existe no Clang) | Exige cuidado com TLS | **Usar no AOT** |
| SDL2 do devkitPro | Livre; já usamos SDL2 | Thread de áudio com prioridade mínima | Usar no máximo para entrada |
| SDL3 oficial | Suporta Switch | **Exige NDA com a Nintendo** | Descartar |
| Rust no console | Nosso launcher é Rust | Tier 3, e egui não tem suporte de janela lá | Não usar no console |

**TLS com Clang.** O Clang lê variáveis por thread pelo registrador `TPIDR_EL0`; a libnx guarda o
ponteiro em outro lugar. O kernel do Atmosphère salva e restaura esse registrador
[Comprovado], então basta preenchê-lo no início de cada thread [Hipótese]. O AOT PPU
otimizado não usa TLS; o SPU usa bastante [Testado]. Alternativa: compilar o SPU com GCC.

## 6. APIs gráficas

| API | Situação no homebrew | Trabalho para nós |
|---|---|---|
| **Vulkan (NVK)** | Funciona em vários projetos; ligação estática, sem loader | **Pequeno**: carregamento e superfície |
| OpenGL (Mesa) | Maduro; usado pelos ports de N64 | Médio: a versão Android não inclui mais OpenGL |
| deko3d | API nativa e leve, mantida pelo devkitPro | Grande: backend e tradução de shaders novos |
| NVN | API oficial, só com o SDK da Nintendo | Descartada |

**Por que Vulkan** **[Testado no código]**: nosso backend pede Vulkan 1.0 e só a extensão
`VK_KHR_swapchain`. O NVK do Switch anuncia Vulkan 1.3 ou 1.4, conforme a versão.
As texturas BC1 a BC3 são padrão em GPUs dessa família [Hipótese até consultar o driver].

| Driver | Licença | Observação |
|---|---|---|
| [danfromtico/mesa-switch](https://github.com/danfromtico/mesa-switch) | **MIT** | Mesa 26.3.1, atualizado em 24/12/2026. **Preferido** |
| [nxvk](https://github.com/PalindromicBreadLoaf/nxvk) | Arquivos novos em **GPL-2.0+** | Boa documentação; o binário passa a seguir a GPL |
| [turbo-switch-vulkan](https://github.com/kkozhelin/turbo-switch-vulkan) | MIT | Binários prontos; ganhos declarados pelo autor |

O driver não é certificado pela Khronos, e há relatos de perda da GPU em sessões longas. O
OpenGL do mesmo projeto fica como plano B.

## 7. Código AOT

Compilação para `aarch64-none-elf`, Cortex-A57 **[Testado]**:

| Unidade | Compilador | Resultado | Código |
|---|---|---|---:|
| PPU `a0009`, versão otimizada do Android | Clang 19 | Compilou | 231 KB |
| PPU `a0003`, versão otimizada do Android | Clang 19 | Compilou | 1,41 MB |
| PPU `a0009`, versão original | Clang 19 | Compilou | 581 KB |
| PPU `a0009`, versão original | GCC 15.2 | Compilou | 390 KB |
| SPU completo (áudio CRI) | Clang 19 | Compilou | 4,87 MB |

As outras oito unidades PPU vêm do mesmo gerador, mas não foram compiladas. Nada foi
executado no console.

- **ABI**: AAPCS64, a mesma do Android. Ponteiros de 64 bits, little-endian.
- **Instruções**: ARMv8.0 com NEON. Não há dependência de x86 no caminho ARM.
- **Atômicos**: o A57 não tem LSE; o compilador usa os pares exclusivos.
- **Exceções C++**: o AOT depende delas, e o toolchain as suporta.

Ajustes: retirar a exigência de `__ANDROID__` em `android_aot_fast.h` e trocar
`-mtune=cortex-a53` por `cortex-a57`. O perfil PGO do Android pode ser o ponto de partida.

## 8. Runtime

### Compilação

Dos 185 arquivos comuns, sem os de D3D12, Metal, testes e entrada de Android **[Testado]**:

| Etapa | Compilam |
|---|---:|
| Sem mudança | 125 |
| Com `sys/mman.h`, `sys/syscall.h` e `dlfcn.h` de teste e os caminhos de include completos | 170 |
| Pendentes | 15 |

| Motivo dos 15 | Arquivos |
|---|---|
| Sinais POSIX (`sigaction`) | `vm_watch.c`, `ppu_loader.cpp` |
| `ucontext` | `win32_compat.c`, `cellFiber.c` |
| Funções ou constantes pequenas ausentes | `sys_mutex.c`, `cellSync2.c`, `cellRtc.c`, `sys_timer.c`, `spu_drain.c`, `spu_channels.c`, `rsx_vulkan_backend.c`, `perf_metrics.c` |
| Rede | `cellNet.c`, `cellNetCtl.c`, `psnr.c` |

Compilar não é ligar: as funções por trás desses cabeçalhos ainda precisam ser escritas.

### Memória

O Horizon **não aloca memória sob demanda**. O runtime conta com isso em dois pontos.

Medição do build Linux por cerca de 78 s **[Testado]**. A execução ficou na abertura e nos
menus; não confirmei a entrada em fase.

| Região | Reservado hoje | Tocado |
|---|---:|---:|
| Principal, `0x10000000` | parte dos 4 GiB | 184 MiB |
| Vídeo, `0xC0000000` | parte dos 4 GiB | 249 MiB |
| Imagem do jogo e outras | parte dos 4 GiB | 4 MiB |
| **Pilha de cada thread do jogo** | **256 MiB** | **até 132 KiB** |

1. **Janela de 4 GiB.** `vm_base` precisa ser múltiplo de 4 GiB. A solução é reservar só o
   endereço e mapear as regiões usadas, cerca de 480 MiB. O Atmosphère permite isso
   explicitamente para homebrew [Comprovado].
2. **Pilhas.** Com cerca de 17 threads do jogo, 256 MiB cada somariam mais de 4 GB. Usar 1 MiB
   por thread, com margem maior na principal, após medir numa fase.

### Demais pontos

| Recurso | Situação | Ação |
|---|---|---|
| Vigia de escrita por falha de página | Desligada por padrão | Manter desligada |
| Proteção de memória comprimida da GPU | Usa falha de página para diagnóstico | Desligar a proteção; manter a checagem explícita |
| Suspender threads por sinal | Só diagnóstico | Excluir |
| Fibers | Assembly atual só aceita Apple; `ucontext` não existe | Adaptar o assembly para ELF |
| Prioridades | Threads normais recebem 0x3B, com divisão de tempo | Começar assim, depois definir núcleos |

## 9. Controles, áudio e arquivos

| Área | Estratégia |
|---|---|
| Joy-Con e Pro Controller | `padConfigureInput` com os estilos padrão; mapear por posição (B é ✕, A é ○) |
| Analógicos | `padGetStickPos`, convertidos para 0 a 255 |
| Vibração | `hidSendVibrationValues` |
| Áudio | `audout` direto, 48 kHz, em thread de prioridade alta |
| Jogo | `sdmc:/switch/sonic4/game/`, com o conteúdo de `Prepared` |
| Saves e configuração | `sdmc:/switch/sonic4/save/` e `config/` |
| Troca segura de saves | `rename` **não substitui** um arquivo existente [Testado no console]. Guardar o save anterior como backup antes da troca e recuperá-lo na abertura |
| Suspensão, dock e HOME | Eventos do applet; pausar áudio e recriar a swapchain |
| Saída | Retorno normal de `main`, sem `_exit` |

O launcher atual não roda no console. Fluxo proposto: o launcher do PC importa PKG e RAP e
ganha a opção "Exportar para Switch". A pasta exportada precisa incluir a configuração que o
runtime usa para ler arquivos EDAT, ou o preparo passa a decifrá-los antes.

## 10. Transferência

| Método | Requisito | Uso |
|---|---|---|
| **nxlink por Wi-Fi** | Homebrew Menu aberto, tecla Y | **Ciclo diário**: envia, executa e devolve o log |
| MTP por USB (DBI ou Sphaira) | Um deles já instalado | Dados do jogo, cerca de 265 MB |
| Cartão SD como disco pelo Hekate | Reiniciar no Hekate; ferramentas USB, SD Card | Alternativa sem instalar nada |
| Leitor de cartão | Console desligado | Alternativa simples |

No Hekate, escolha **somente o SD Card**, nunca BOOT0, BOOT1 ou eMMC, e ejete antes de
desconectar. O cabo no estado atual não transfere arquivos.

## 11. Compilação e pacote

```
AOT (Clang) + runtime (GCC) + driver NVK (estático)
  -> sonic4.elf -> nacptool (nome, autor, versão) -> elf2nro (ícone, RomFS) -> sonic4.nro
```

- Um script `scripts/build-switch.sh`, no molde de `build-android.sh`.
- Imagem do devkitA64 fixada por digest, não por `latest`.
- O NRO leva código, shaders e interface. **O jogo fica fora dele**, no cartão.
- NRO sozinho não resolve memória: o modo de abertura continua importando.
- Um atalho na tela inicial exigiria patches de assinatura. Fica fora do escopo.

## 12. Desempenho

### CPU: o maior risco

Custos medidos por vocês no trecho pesado de Splash Hill (logs de `perfwork`):

| | Tectoy On (8x A53) | Moto G42 |
|---|---:|---:|
| Desenho, principal e RSX, por quadro | 20,5 + 18,0 + 17,0 ms | 8,6 + 7,0 + 8,2 ms |
| SPU, mixagem e CRI, por segundo | 1,4 s | 0,7 s |
| FPS | 34 | 37 |

**Estimativa [Hipótese].** Um A57 a 1020 MHz rende algo próximo de um A53 a 2 GHz. No Tectoy, esse
trecho ocupa cerca de 3,3 núcleos a 34 FPS, e o Switch oferece 3. Portanto:

- trechos leves: perto de 60 FPS, com pouca folga;
- trechos pesados: por volta de 30 FPS ou menos, com risco de lentidão;
- o áudio (SPU e mixagem) consome quase metade da CPU disponível e é o primeiro alvo.

Só uma medição no console confirma isso.

### GPU

O G42 gasta 22 ms por quadro em 1080p. Em 1280x720 são 44% dos pixels. Deve caber no modo
portátil [Hipótese]. No dock, começar em 720p e subir depois.

### Sem overclock

Todas as metas usam os clocks normais. O sistema oferece aos aplicativos um modo oficial de
CPU mais rápida para carregamentos (`appletSetCpuBoostMode`). Ele muda a frequência, então só
será usado com a sua autorização.

## 13. Limitações e riscos

| Risco | Chance | Impacto | Como reduzir |
|---|---|---|---|
| CPU insuficiente nos trechos pesados | Alta | Alto | Medir cedo; PGO no A57; otimizar o áudio |
| Erros ou perda da GPU no NVK | Média | Alto | Fixar a versão; sessão longa; OpenGL como plano B |
| Falha ao mapear a janela de 4 GiB | Baixa | Alto | Funcionou no console, em uma execução; repetir em várias aberturas |
| Pilha maior que o medido em alguma fase | Média | Médio | Medir em fase; página de guarda |
| Pausas ao compilar shaders | Alta | Médio | Cache no cartão e cache inicial no pacote |
| Regressão nas outras plataformas | Baixa | Alto | Alvo separado; mudanças comuns com `__SWITCH__` |
| Distribuição do NRO, que contém código derivado do jogo | - | - | Decisão sua. O WindWakerHDNX distribui um montador, não o NRO |

## 14. Complexidade

| Parte | Tamanho | Motivo |
|---|---|---|
| Compilar AOT | Pequeno | Já compila |
| Entrada, controles, áudio, arquivos | Pequeno a médio | APIs diretas |
| Memória, pilhas e funções POSIX | **Médio** | Ponto mais delicado do runtime |
| Vulkan sobre NVK | Médio | Backend pronto; driver a compilar e validar |
| Pacote e exportação no launcher | Pequeno | Molde existente |
| Desempenho em clocks normais | **Grande** | Sem garantia de 60 FPS |

## 15. Arquitetura recomendada

Alvo de compilação: `aarch64-none-elf` com `__SWITCH__`. Nome no projeto: `switch`.

```
PPU/SPU AOT          compartilhado com Android (Clang, cortex-a57)
Runtime ps3recomp    base Android + trechos __SWITCH__
  Memória            nova: janela de 4 GiB por regiões
  Threads, POSIX     novas funções pequenas; pilhas de 1 MiB
Renderer RSX         backend Vulkan atual
  Driver             NVK estático (mesa-switch, MIT); superfície NWindow
Plataforma           nova: runtime/switch/ (entrada, áudio, controles, applet, log)
Preparo do jogo      no PC, com exportação para o cartão
```

As três cópias atuais do runtime divergem entre si. **Não recomendo criar uma quarta.** O Switch
deve compilar a árvore de Android, com `runtime/switch/` contendo só a camada de plataforma.

Alternativas avaliadas:

| Alternativa | Por que não |
|---|---|
| Backend deko3d próprio | Refaz o renderer e a tradução de shaders sem prova de ganho |
| OpenGL primeiro | O backend mais testado em ARM64 é o Vulkan |
| Linux ou Android no Switch | Não é uma aplicação homebrew nativa |

### Etapas

1. **Protótipo** no console: confirma ambiente, memória e serviços. **Concluída.**
2. **Teste Vulkan**: triângulo e consulta de formatos com o NVK compilado da fonte.
3. **Runtime sem imagem**: AOT chega ao laço do jogo com vídeo nulo. **Mede a CPU real.**
4. **Imagem**: backend Vulkan, menus e primeira fase.
5. **Áudio, controles, saves e ciclo de vida.**
6. **Desempenho**: PGO, núcleos e áudio.
7. **Pacote** e exportação pelo launcher.

A etapa 3 é o ponto de decisão: ela mostra se 60 FPS é uma meta realista.

## 16. Protótipo mínimo

Pronto em `experiments/nintendo-switch/probe/`, isolado do jogo. **Compila e gera um NRO válido
de 305 KB, e passou em todos os testes no console [Testado].**

| Pedido | No protótipo |
|---|---|
| Inicialização e tela | Relatório na tela e quadrado móvel |
| Controles | Botões, analógicos e vibração |
| Áudio | Tom de 440 Hz ao segurar A |
| Arquivos | Escrita, leitura e troca de arquivo em pasta própria |
| Encerramento | Botão + e retorno normal |
| Riscos do port | Janela de 4 GiB, 28 threads com 1 MiB, TLS, exceções e `TPIDR_EL0` |
| Dados do console | Modelo, firmware, Atmosphère, emuMMC, memória e clock da CPU |

| Resultado no console | Valor |
|---|---|
| Janela de 4 GiB alinhada, com 472 MiB mapeados | OK |
| 28 threads, pilha de 1 MiB, TLS, exceções, `TPIDR_EL0` | 28 de 28 |
| Cartão SD, 8 MiB | Escrita em 818 ms, leitura em 109 ms |
| `rename` sobre arquivo existente | Não funciona |
| Áudio | 48 kHz, 2 canais |
| Tela, som, vibração, analógico e saída | Funcionaram, segundo a sua verificação |

O teste não cobre Vulkan, código AOT nem desempenho do jogo.

Ele escreve só em `sdmc:/switch/sonic4-probe/`. Não lê número de série, chaves nem contas.

## Fontes

- Atmosphère: [versões](https://github.com/Atmosphere-NX/Atmosphere/releases), kernel
  (`kern_svc_code_memory.cpp`, `kern_exception_handlers_asm.s`) e
  [documentação do loader](https://git.nold.in/nold/Atmosphere/raw/branch/pgl/docs/modules/loader.md)
- [libnx](https://github.com/switchbrew/libnx), [deko3d](https://github.com/devkitPro/deko3d),
  [SDL do devkitPro](https://github.com/devkitPro/SDL),
  [imagem devkitA64](https://hub.docker.com/r/devkitpro/devkita64)
- [SDL3 no Switch](https://wiki.libsdl.org/SDL3/README-switch/raw)
- [Rust para Switch](https://github.com/rust-lang/rust/blob/master/src/doc/rustc/src/platform-support/aarch64-nintendo-switch-freestanding.md)
- [Guia de recompilações N64 no Switch](https://github.com/brendongl/n64recomp-switch-guide)
- WindWakerHDNX: `docs/switch.md`, `docs/recomp-a57.md`, `switch_host.cpp`
- UnleashedRecomp-NX: `docs/SWITCH-PERFORMANCE.md`, `kernel/memory.cpp`
- [Sphaira](https://github.com/NaGaa95/sphaira), [DBI](https://github.com/rashevskyv/dbi)
- Projeto: `docs/PERFORMANCE_OPTIMIZATION_REPORT.md`
