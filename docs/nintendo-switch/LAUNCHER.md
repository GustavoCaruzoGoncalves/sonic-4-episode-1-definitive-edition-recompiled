# Launcher no Nintendo Switch

`sonic4-launcher.nro` é o launcher de `launcher/`, com as mesmas telas do PC e do Android. Só a janela,
a entrada e a ligação com o sistema são próprias do Switch.

Legenda usada nas tabelas:

- **console**: visto funcionando no console, com captura e log.
- **código**: existe e compila, mas ainda não foi provado no console.

## Compilar

    rustup target add aarch64-unknown-linux-gnu
    DEVKITPRO=/opt/devkitpro scripts/build-switch-launcher.sh

Saída: `build/switch-launcher/sonic4-launcher.nro`. Sem `DEVKITPRO`, o script usa a cópia em
`build/switch-launcher/devkitpro`. São necessários devkitA64, libnx, switch-mesa e switch-libdrm_nouveau.
O endereço do servidor online é fixado na compilação, como nas outras plataformas (`SONIC4_ONLINE_API`).
Sem ele, o launcher mostra "Online não disponível nesta versão".

## Arquitetura

| Parte | Onde | Função |
|---|---|---|
| Telas, idiomas, configurações | `launcher/src` | O mesmo código das outras plataformas, com `cfg(switch)` nas diferenças |
| Laço principal | `launcher/switch/host` | Controle, toque, egui e desenho com `egui_glow` |
| Tipos do eframe | `launcher/switch/eframe` | `App`, `Frame` e `CreationContext`, sem winit |
| Console | `launcher/switch/native/nxl_host.c` | Tela (EGL), controles, teclado, fontes, conexão com o PC |
| Biblioteca C | `launcher/switch/native/glc_abi.c` | O que o `std` do Rust espera do Linux, feito com newlib e libnx |
| Log e threads | `launcher/switch/native/nxl_glue.c` | Versão que termina, para o jogo abrir depois |

O Rust é compilado para `aarch64-unknown-linux-gnu` com `--cfg switch`. Os números e as estruturas do
Linux (erros, `open`, `stat`, sockets, `futex`) são diferentes dos da newlib. Por isso o script renomeia
essas funções dentro do arquivo do Rust (`glc_symbols.txt`), e `glc_abi.c` faz a conversão. Se uma
dependência nova usar outra função do sistema, acrescente-a nos dois arquivos.

Alternativas descartadas:

| Alternativa | Motivo |
|---|---|
| `aarch64-nintendo-switch-freestanding` | Não tem `std`, e o launcher e suas dependências precisam dele |
| winit/eframe | Não têm suporte ao Switch |
| wgpu com NVK | Funcionaria, mas leva o driver inteiro para dentro do launcher sem ganho visível |
| Reescrever em C++ ou SDL | Duplicaria todas as telas |

## Controles

| Botão | Ação |
|---|---|
| Direcional ou analógico esquerdo | Mover o foco |
| A | Confirmar |
| B | Voltar ou fechar a lista aberta |
| L / R | Trocar de seção |
| ZL / ZR | Trocar de página nas configurações |
| Analógico direito | Rolar |
| + | Sair, na tela inicial |
| Toque | Igual ao do Android |

Qualquer controle conectado (portátil ou jogadores 1 a 4) navega. Um Joy-Con sozinho é lido na
horizontal: o analógico é girado, o botão da direita confirma, o de baixo volta, e SL/SR valem L/R.
Testado no console com Joy-Con virtuais: direções nos dois lados e confirmar no esquerdo. Faltam SL/SR
(o serviço dos controles virtuais não os envia) e os controles reais.

Para cima e para baixo vão sempre à linha seguinte (`ui/next_row.rs`): cada opção vale pela largura
inteira da linha. A busca do egui, em cone, pulava botões e chaves fora do alinhamento.

### Controles físicos do jogo

A página "Áudio & Controle" edita `game/controls.conf` por `launcher/native/controls.c`, que usa
o código do próprio jogo (`runtime/common/controls/pad_map.c`, `pad_text.c`):
mesmos padrões, limites, formato e textos. Combinações de botões e o atalho da tela de opções só mudam
dentro do jogo; aqui são mostrados. Testado: valores salvos, presentes ao reabrir o launcher e, com um Pro
Controller virtual, pular em Y em vez de B (bloco gravado para o portátil e copiado para `[pro]` pelo PC).
`switch_dev.py key` não serve para esse teste: entra depois do mapeamento.

## Funções: PC × Android × Switch

| Função | PC | Android | Switch | Estado no Switch |
|---|---|---|---|---|
| Boas-vindas | sim | sim | sim | console |
| Início, com vídeo de fundo | sim | sim | sim | console |
| Conquistas | sim | sim | sim | console (lista) |
| Online, conta e classificação | sim | sim | sim | console: abas, entrar, sessão mantida ao reabrir e baixar o save da conta; enviar save ainda não |
| Usuário do console | – | – | escolhido ao abrir o launcher | Cada usuário tem save, conquistas e conta online próprios; a foto e o nome vêm do console. O launcher não pergunta de novo quando volta do jogo. **Ainda não testado no console** |
| Várias contas online | sim | sim | uma por usuário do console | Para trocar de conta, troca-se o usuário |
| Amigos | sim | sim | sim | **ainda não testado no console** |
| Cópia do save antes de cada jogo | – | – | 5 por jogador, em `Backups/saves` | Até a 1.0.1 a cópia não achava o save |
| Importar ZIP, PKG e RAP | janela do sistema | seletor do sistema | navegador de pastas próprio | console: PKG e RAP separados, importados pelo usuário, que zerou o jogo; ZIP em 2027-01-01, edições dos EUA, do Japão e da Ásia |
| Jogo já preparado no cartão | – | – | reconhecido ao abrir | console |
| Mudar a pasta de dados | sim | não | não | A pasta é definida na compilação (`NX_APP_ROOT`; padrão `switch/sonic4-probe`), com os dados em `game/` |
| Gráficos | sim | sim | sim | console (tela) |
| API gráfica | Vulkan, OpenGL e outras | só Vulkan | só Vulkan | O jogo no Switch só tem Vulkan; a tela explica |
| Resolução | várias | 720p ou 1080p | automática (720p no portátil, 1080p na dock), 720p ou 1080p | console no portátil; dock ainda não |
| Modo de janela | sim | não | não | O jogo ocupa sempre a tela inteira; a tela explica |
| Áudio | sim | sim | sim | console (tela) |
| Teste de controles | sim | sim | sim | console |
| Teclado como controle | sim | sim | sim, USB | |
| Controles físicos do jogo | página própria | página própria | página própria e `controls.conf` | console: salva, reaparece e muda o botão de pular |
| Controles de toque | – | editor nativo | página própria e `touch.conf` | console: modo, direcional e opacidade mudam o jogo |
| Overlay de desempenho | sim | sim | sim | console (tela); no jogo, dois toques com dois dedos |
| 16 idiomas | sim | sim | sim | console em inglês, português e russo; nomes em japonês, coreano e chinês |
| Verificar versão nova | sim | sim | sim | console; ver "Relógio" |
| Instalar versão nova | sim | sim | sim | Também dá para copiar a pasta `switch` do ZIP novo por cima da antiga |
| Links | navegador | navegador | janela com QR code | console |
| Digitar texto | teclado | teclado do sistema | teclado do console | console: usado pelo usuário para entrar na conta |
| Diagnóstico em ZIP | escolher a pasta | compartilhar | salvo em `game/Launcher/` | console |
| Abrir pasta | sim | não | não | O console não tem gerenciador de arquivos |
| Jogar e voltar ao launcher | processo filho | atividade | troca de programa | console: ida ao jogo, leitura do resultado e volta pelo menu rápido |
| Usuários | contas do aparelho | contas do aparelho | usuários do console | console: pergunta ao abrir; save, conquistas e conta de cada um |

## Como as opções chegam ao jogo

O launcher grava `game/play.env`, com linhas `CHAVE=VALOR`, pelo mesmo módulo do Android
(`platform/bench_env.rs`). Depois termina todas as suas threads e pede ao carregador que abra
`sonic4-game.nro play restart`. Ao sair, o jogo reinicia o aplicativo da tela inicial. Se o atalho for o
do launcher, ele reabre e lê em `sonic4.log` como o jogo terminou. Aberto pelo Homebrew Menu, é o Homebrew
Menu que volta.

A fonte das opções é sempre `game/Config/launcher_config.toml`; `play.env` é só saída. Os controles de
toque ficam em `game/touch.conf`, que guarda apenas o que difere do padrão. Durante o jogo, um toque no
botão MENU abre o menu rápido, onde ficam as opções de toque, e segurá-lo por 0,5 s entra na edição ou sai dela. O atalho (− por
padrão) só liga e desliga os controles de toque.

### Menu rápido

Abre com + e − juntos ou com o botão MENU da tela. Uma fase em andamento pausa enquanto ele está aberto.
Tem: continuar, controles, opções de toque, painel de desempenho e voltar para o launcher.

### Qual usuário do console

O launcher pergunta sempre que o jogador o abre. Só não pergunta quando um programa nosso abre o outro: o
launcher grava `Config/Online/console-user.next` antes do jogo, e o jogo grava `console-user.back` ao
terminar sozinho. O recado vale por 10 segundos e uma única vez. O tempo é contado desde que o console foi
ligado, porque o relógio pode nunca ter sido acertado. Fechar pelo menu Home não deixa recado.

### Provado no jogo

Valores mudados em `launcher_config.toml`, conferidos em `play.env` e depois no jogo, no portátil:

| Opção | O que se viu |
|---|---|
| Idioma | jogo em inglês e em português |
| Limite de quadros 30 | 29,97 FPS estáveis |
| Botão de confirmação A (○) | B não avança, A avança |
| Filtro anisotrópico 8× | log: `mode=forced applied=8x` |
| Resolução das cenas nativa | log: `offscreen 1920x1080 -> native` |
| Controles de toque | direcional, 35% de opacidade e sempre visíveis |

Chegam ao jogo, mas o efeito ainda não foi medido: VSync, sincronização estrita, agrupamento de
desenhos, apresentação direta, filtro de saída, silenciar, desligar o áudio e avisos de conquistas.

### Opções que o Switch não deixa mudar

- **Shaders Guest SPIR-V** e **Downmixer**: desligadas, o jogo encerra com o código 86. A tela as mostra
  ligadas, com o motivo, e o launcher sempre envia `1`.
- **Modo de shader, threads de shader e RSX em várias threads**: fixos em síncrono, 0 e desligado. Medido pela
  sessão do jogo na fase 1, duas partidas de cada: 16 a 19 quadros acima de 20 ms com shader assíncrono e
  RSX em várias threads, 2 a 3 no padrão. Configurações antigas são corrigidas ao carregar.
- **Cache de pipeline desligado**: usa uma pasta que não existe. `/dev/null` não serve, porque no Switch
  vira um arquivo de verdade na raiz do cartão.

### Memória na troca de programa

O jogo recebe a memória do launcher. Uma página ainda presa (pilha de thread, por exemplo) derruba o
aplicativo com a tela de erro do Atmosphère. O `pthread_detach` da libnx não faz nada, e o Rust solta
threads assim; por isso `glc_abi.c` guarda essas threads e as recolhe com `join`. Antes de sair,
`locked_heap()` confere a memória. Se algo ficou preso, o launcher escreve a lista em `launcher.log` e
reinicia o aplicativo em vez de abrir o jogo.

## Relógio

Se a data do console for anterior à compilação (por exemplo, 01/01/2000), nenhum certificado HTTPS é
válido. Nesse caso o launcher consulta `pool.ntp.org` e usa essa hora só para si. O relógio do console
não é alterado. Se a consulta falhar, as funções de rede ficam sem conexão.

## Limitações conhecidas

- O servidor online só distingue Windows, Linux e Android. O Switch aparece como Linux.
- O tamanho do buffer de áudio é salvo e enviado, mas hoje só a saída de áudio do Windows o usa.
