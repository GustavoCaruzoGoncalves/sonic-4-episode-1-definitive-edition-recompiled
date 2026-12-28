# Launcher Android: reconstrução em Rust, somente Vulkan

O launcher Android passou a ser o launcher do PC. As duas versões usam o mesmo crate Rust
(`launcher/`), com as mesmas telas, a mesma configuração e a mesma lógica. No Android ele é
desenhado com Vulkan, e o OpenGL ES foi removido do produto.

Validado em um **Moto G42** (Snapdragon 680, Adreno 610, Android 16, Vulkan 1.1.128) em
22 e 23/12/2026.

- [1. Diagnóstico inicial](#1-diagnóstico-inicial)
- [2. Arquitetura](#2-arquitetura)
- [3. Vulkan](#3-vulkan)
- [4. Remoção do OpenGL ES](#4-remoção-do-opengl-es)
- [5. Funcionalidades: PC × Android](#5-funcionalidades-pc--android)
- [6. Configurações](#6-configurações)
- [7. Testes](#7-testes)
- [8. Capturas](#8-capturas)
- [9. Limitações e pendências](#9-limitações-e-pendências)
- [10. Como reproduzir](#10-como-reproduzir)

## 1. Diagnóstico inicial

**PC.** Um crate Rust com egui/eframe (janela desenhada com OpenGL via `glow`). Guarda tudo em
`Config/launcher_config.toml`, importa o jogo com o crate `prep`, inicia o runtime como
processo separado e passa as opções por variáveis de ambiente.

**Android, até a 0.9.0-beta.2.** Outro produto, escrito em Java:

| Ponto | Situação encontrada |
|---|---|
| Interface | Activities montadas em Java, com aparência própria, sem relação de código com o PC |
| Rust | Só a preparação do jogo, por uma biblioteca JNI separada (`android/prepffi`) |
| Configuração | Repetida em `launcher-core.json`, `bench.env` e `installations.json` |
| Vulkan × GLES | Seletor na interface, com dois renderizadores no runtime |
| Opções gráficas | Altura, apresentação, filtro e anisotropia. Proporção, filtro e anisotropia não tinham efeito no renderizador Vulkan do Android |
| Ausentes | Boas-vindas, gerenciamento da instalação, diagnóstico, logs, exportação, Sobre, 16 idiomas do PC e detecção de GPU |

**O que podia ser compartilhado:** interface, tema, estado, configuração, catálogo, importação,
troféus, atualizações, logs, diagnóstico e idiomas. **O que é próprio do Android:** seletor de
arquivos, instalação de APK, teclado, áreas seguras da tela, compartilhamento, controles
conectados e início do jogo em outro processo.

**O que precisava sair para eliminar o GLES:** o seletor, o renderizador e o tradutor de shaders
do runtime, a cópia do SPIRV-Cross, a biblioteca SDL2 compilada com GLES, a exigência no
manifesto, as preferências antigas, os testes e a documentação.

## 2. Arquitetura

```text
launcher/                      crate compartilhado (PC e Android)
  src/ui, app.rs, theme.rs       telas e tema: um só código
  src/config.rs                  configuração: fonte única (TOML)
  src/platform/
    desktop.rs                   serviços do PC
    android.rs                   serviços do Android, por JNI
    bench_env.rs                 opções -> arquivo lido pelo runtime
    legacy_android.rs            migração do launcher em Java
  src/runtime.rs                 início do jogo no PC
  src/runtime_android.rs         início e acompanhamento do jogo no Android
  src/android_entry.rs           entrada do app e criação do Vulkan
android/launcher/              gera libsonic4launcher.so (10 linhas)
android/app/                   camada Java
  LauncherActivity               NativeActivity: superfície e serviços do sistema
  Sonic4Activity                 hospeda o jogo (SDL2), no processo :game
  Touch*                         controles de toque desenhados sobre o jogo
```

**Por que egui também no Android.** Era a única opção que mantém a mesma interface nos dois
lados sem reescrever as telas. O eframe já funciona em `NativeActivity`, e o `wgpu` permite
compilar apenas o caminho Vulkan. No PC nada mudou: continua com `glow`.

**O que ficou em Java.** O que só o sistema oferece a uma Activity e os controles de toque, que
são uma `View` sobre a superfície do jogo. Nenhuma preferência do launcher é decidida em Java.
A posição e a opacidade dos botões de toque continuam no arquivo próprio deles.

**Adaptação à tela.** Abaixo de 700 pontos de largura, a barra lateral vira barra inferior com
menu "Mais", as colunas são empilhadas e os botões principais ocupam a linha. Em paisagem
voltam a barra lateral e as duas colunas do PC. As dicas que no PC aparecem ao passar o mouse
viram um "i" tocável. Campos de texto abrem o editor do sistema, com acentos e sugestões.

**Dois processos.** O launcher e o jogo são separados. Em aparelhos com pouca memória o Android
encerra o launcher durante o jogo; ao voltar, ele reencontra a sessão pelo
`runtime_session.json` e pelo processo ativo. Isso ocorreu e foi confirmado no Moto G42.

**Menu durante o jogo.** O botão Voltar era ignorado pelo jogo. Agora ele abre: continuar,
controles de toque, ir para o launcher e fechar o jogo.

## 3. Vulkan

| | PC | Android |
|---|---|---|
| Janela do launcher | egui sobre OpenGL (`glow`) | egui sobre `wgpu`, só com Vulkan |
| Jogo | `rsx_vulkan_backend.c` (há também OpenGL no PC) | `rsx_vulkan_backend.c`, única opção |
| Superfície do jogo | criada pelo SDL2 | SDL2, por `ANativeWindow` e `VK_KHR_android_surface` |
| Diagnóstico | `ash`, em `launcher/src/hardware.rs` | o mesmo código |

O renderizador do jogo tem a mesma origem nas duas plataformas, mas há uma cópia em cada pasta
`runtime/`. Essa divisão já existia, e unificá-la exigiria mexer no runtime do PC. O que faltava
no Android foi trazido da versão do PC:

- proporção da imagem (automática, 16:9, 4:3 e esticada);
- filtro de escala (linear ou nearest);
- anisotropia forçada, limitada ao que a GPU informa.

Se o Vulkan não iniciar, o app mostra uma mensagem com o erro e a GPU encontrada, sem tentar
outra API ([captura](screenshots/24_falha_vulkan.png), obtida com uma falha provocada).

## 4. Remoção do OpenGL ES

Removidos: `rsx_gles_backend`, `rsx_shader_gles`, o teste de GLES, `third_party/SPIRV-Cross` do
runtime Android, a escolha de backend, a ação `SET_GRAPHICS_BACKEND`, o recurso `opengles` do
manifesto (que agora exige Vulkan) e as telas Java que ofereciam a opção.

A última dependência estava escondida no **SDL2**, que se ligava a `libGLESv1_CM` e
`libGLESv2`. Ele agora é compilado com `SDL_OPENGLES=OFF`. O script de build para Linux e o CI
falham se uma biblioteca verificada voltar a se ligar ao GLES.

**Preferências antigas.** Na primeira abertura, os arquivos do launcher em Java são convertidos
para o TOML e renomeados para `.migrated`. "gles" vira Vulkan, e o jogo já instalado é adotado
sem nova importação.

Busca final (`opengl es`, `gles`, `egl`), por tipo de ocorrência:

| Onde | Tipo |
|---|---|
| `launcher/src/platform/legacy_android.rs`, `bench_env.rs`, `config.rs` | Código ativo: só a migração para Vulkan e seus testes |
| `scripts/build-android.sh`, `build_android.ps1`, `android.yml` | Código ativo: desliga ou proíbe GLES |
| `runtime/linux/.../launcher_config.h.in` | Compartilhado: texto de identificação do build Linux |
| `launcher/Cargo.toml`, `docs/LINUX_MINT_VULKAN_SETUP.md` | Comentário e nota de remoção |
| `docs/evidence/`, `docs/audit/` | Histórico: registros de medições e auditorias anteriores |
| `android/FASE1_RELATORIO.md`, `CONTINUIDADE_MODERNIZACAO.md` | Histórico, agora com aviso no topo |

Não há código GLES do app no Android. O próprio sistema ainda carrega EGL/GLES nos processos,
porque o Android desenha assim as suas Views; isso não depende do app.

## 5. Funcionalidades: PC × Android

| Funcionalidade | PC | Android | Observação |
|---|:-:|:-:|---|
| Boas-vindas | ✔ | ✔ | |
| Início, iniciar e parar o jogo | ✔ | ✔ | Android tem também "Continuar jogo" |
| Importar ZIP | ✔ | ✔ | Seletor de arquivos do sistema, sem permissão de armazenamento |
| Importar PKG + RAP | ✔ | ✔ | Mesmo código; no aparelho foi testado o ZIP |
| Arrastar e soltar | ✔ | — | Não se aplica; usa-se o seletor |
| Verificar, reimportar, trocar RAP, remover | ✔ | ✔ | No aparelho foi testada a verificação |
| Mudar a pasta de dados | ✔ | — | O Android só permite a pasta privada; a tela mostra e explica |
| Gráficos | ✔ | ✔ | Ver a seção 6 |
| Áudio e controles | ✔ | ✔ | Android acrescenta os controles de toque |
| Conquistas, filtros e busca | ✔ | ✔ | |
| Diagnóstico, GPU e logs | ✔ | ✔ | Android acrescenta "Compartilhar logs" |
| Exportar pacote de diagnóstico | ✔ | ✔ | |
| Atualizações | ✔ | ✔ | Android baixa o APK e abre o instalador |
| Sobre e 16 idiomas | ✔ | ✔ | |
| Online (conta, progresso, comunidade) | ✔ | ✔ | Sem servidor configurado, a tela informa isso |
| Idioma do jogo segue o do launcher | ✔ | ✔ | No aparelho: português e coreano |
| MangoHud | Linux | — | Ferramenta de PC |

## 6. Configurações

`Config/launcher_config.toml` é a única fonte. O `bench.env` é só saída: é reescrito a cada
início do jogo.

Valores escolhidos na interface do Moto G42 e o que o renderizador registrou:

| Opção | Escolhido | `sonic4.log` |
|---|---|---|
| Apresentação | FIFO | `present_mode 2` (antes, Mailbox: `1`) |
| Anisotropia | 16× | `mode=forced requested=16x applied=16x` |
| Resolução da cena | Total | `1920x1080 -> native` (antes, automática: `1280x720`) |
| Proporção | Esticar | imagem ocupa a tela toda ([captura](screenshots/21_jogo_esticado.png)) |

O filtro de escala (Nearest) ficou salvo e foi entregue ao runtime, mas o log não o registra, e
a diferença visual não foi medida.

A tela de Gráficos mostra o que esteve **em uso na última sessão**, lido do log do jogo. Opções
do PC sem efeito no Android aparecem em um cartão próprio com o motivo, sem controle falso:
MSAA, modos de shader, Full Barrier, modo de janela e OpenGL.

## 7. Testes

**No aparelho**

| Teste | Resultado |
|---|---|
| Migração da versão em Java | Idioma e jogo mantidos, backend Vulkan |
| Importação de ZIP real (196 MB) | Cerca de 10 s, hashes conferidos |
| Jogo pelo launcher | Vulkan, chave de áudio correta, tela de título |
| Ir ao launcher e voltar | Imagem redesenhada; parar retorna código 0 |
| Início, minimizar, retomar | Mesmo processo |
| Tela apagada e desbloqueio | Volta à mesma tela |
| Processo encerrado pelo sistema | Reabre e recupera a sessão |
| APK final, com todas as integrações | Menu, Online, idiomas e uma fase jogada por toque |
| Rotação | Retrato e paisagem, também durante a abertura |
| Configuração inválida | Vira `.corrupt.bak`; o jogo é readotado |
| Configuração ausente | Recriada; o jogo é readotado |
| Falha de Vulkan (provocada) | Mensagem com o motivo |
| CPU parado e em segundo plano | 0 ticks em 5 s |
| Abertura a frio | 0,7 a 1,0 s |

**Defeitos encontrados no aparelho e corrigidos**

1. Uma rotação ou troca de foco antes da primeira janela fechava o app em silêncio. O eframe
   interpreta o evento como encerramento. O laço agora é retomado; provocado 3 vezes, abriu nas 3.
2. "GitHub indisponível" quando nada havia mudado: a resposta 304 sem corpo era tratada como
   erro. Afetava também o Linux.
3. Os botões de toque mudavam de lugar para sempre quando a tela passava por retrato.
4. No PC, a troca de versão do egui deixou alguns ícones coloridos. Os símbolos agora vêm
   embutidos e são iguais nas duas plataformas.
5. Áreas seguras ignoradas, primeiro gesto de rolagem perdido e símbolos ausentes na fonte.

**Automatizados**

| Verificação | Resultado |
|---|---|
| `cargo test` em `launcher` | 74 aprovados, 1 ignorado |
| `cargo test` em `prep` | 13 aprovados |
| Compilação do launcher para Windows (`cargo check`) | Sem erros |
| Compilação do launcher para Android (`--locked`) | Sem erros |
| `assembleDebug` e `assembleRelease` | Geram o APK; o de release tem 39 MB e sai sem assinatura |
| Bibliotecas do APK de release ligadas a GLES/EGL | Nenhuma das 3 |
| `scan_release.py` no APK de release | 0 ocorrências de chaves ou segredos |

## 8. Capturas

Todas do Moto G42, salvo as marcadas como PC.

| Arquivo | O que mostra |
|---|---|
| [00_antes_java](screenshots/00_antes_java.png) | Launcher anterior, em Java |
| [01_boas_vindas](screenshots/01_boas_vindas.png) | Primeira execução |
| [02_importar](screenshots/02_importar.png) | Importar: ZIP escolhido |
| [03_importar_validado](screenshots/03_importar_validado.png) | Importar: ZIP validado |
| [04_importar_confirmar](screenshots/04_importar_confirmar.png) | Importar: confirmação |
| [05_importar_progresso](screenshots/05_importar_progresso.png) | Importar: em andamento |
| [06_importar_concluido](screenshots/06_importar_concluido.png) | Importar: concluído |
| [07_inicio](screenshots/07_inicio.png) | Início, com a última sessão |
| [08_menu](screenshots/08_menu.png) | Menu "Mais" |
| [09_jogos_verificacao](screenshots/09_jogos_verificacao.png) | Jogos: integridade verificada |
| [10_graficos](screenshots/10_graficos.png) | Gráficos: presets |
| [11_graficos_opcoes](screenshots/11_graficos_opcoes.png) | Gráficos: opções alteradas |
| [12_audio](screenshots/12_audio.png) | Áudio |
| [13_controles](screenshots/13_controles.png) | Controles |
| [14_conquistas](screenshots/14_conquistas.png) | Conquistas |
| [15_diagnostico](screenshots/15_diagnostico.png) | Diagnóstico |
| [16_diagnostico_renderizador](screenshots/16_diagnostico_renderizador.png) | Diagnóstico: renderizador, com erro real em vermelho |
| [17_atualizacoes](screenshots/17_atualizacoes.png) | Atualizações |
| [18_jogo_em_execucao](screenshots/18_jogo_em_execucao.png) | Início com o jogo aberto |
| [19_menu_no_jogo](screenshots/19_menu_no_jogo.png) | Menu dentro do jogo |
| [20_controles_toque](screenshots/20_controles_toque.png) | Ajuste dos controles de toque |
| [21_jogo_esticado](screenshots/21_jogo_esticado.png) | Jogo com a proporção Esticar |
| [22_paisagem_importar](screenshots/22_paisagem_importar.png) | Paisagem: Importar |
| [23_paisagem_graficos](screenshots/23_paisagem_graficos.png) | Paisagem: Gráficos |
| [24_falha_vulkan](screenshots/24_falha_vulkan.png) | Falha de Vulkan (provocada) |
| [25_paisagem_conquistas](screenshots/25_paisagem_conquistas.png) | Paisagem: Conquistas |
| [26_paisagem_sobre](screenshots/26_paisagem_sobre.png) | Paisagem: Sobre |
| [27_online](screenshots/27_online.png) | Online, sem servidor configurado |
| [28_inicio_coreano](screenshots/28_inicio_coreano.png) | Interface em coreano |
| [29_jogo_menu_portugues](screenshots/29_jogo_menu_portugues.png) | Menu do jogo em português |
| [30_trofeu_portugues](screenshots/30_trofeu_portugues.png) | Notificação de troféu (acionada por teste) |
| [31_fase](screenshots/31_fase.png) | Splash Hill Zone, com o APK final |
| [pc_x_android_inicio](screenshots/pc_x_android_inicio.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_graficos](screenshots/pc_x_android_graficos.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_conquistas](screenshots/pc_x_android_conquistas.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_diagnostico](screenshots/pc_x_android_diagnostico.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_audio](screenshots/pc_x_android_audio.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_jogos](screenshots/pc_x_android_jogos.png) | Lado a lado: PC à esquerda, Moto G42 à direita (caminhos do PC ocultados) |
| [pc_x_android_atualizacoes](screenshots/pc_x_android_atualizacoes.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_importar](screenshots/pc_x_android_importar.png) | Lado a lado: PC à esquerda, Moto G42 à direita |
| [pc_x_android_online](screenshots/pc_x_android_online.png) | Lado a lado: PC à esquerda, Moto G42 à direita |

## 9. Limitações e pendências

- **Controle físico não testado.** A leitura de controles está implementada, mas não havia um
  para conectar ao aparelho.
- **Instalação de atualização não testada de ponta a ponta.** A consulta ao GitHub funciona;
  baixar e instalar exige uma versão mais nova publicada.
- **Assinatura.** Os testes usaram o APK de depuração. O de release precisa da chave do projeto.
- **Um só aparelho.** Outras GPUs (Mali, Xclipse) não foram testadas.
- **Encerramento do jogo.** Ao fechar, o log do sistema pode registrar `pthread_mutex_lock called
  on a destroyed mutex`: o runtime encerra com threads ainda ativas. Ocorre depois do fim da
  sessão e não afetou os testes. Corrigir exige alterar o runtime do jogo.
- **Migração de opções.** Quem usava um preset no launcher antigo recebe os valores do preset
  atual de mesmo nome; por exemplo, a anisotropia passa a automática no Equilibrado.
- **Código de saída.** Se o sistema encerrou o launcher durante a partida, a sessão recuperada pode
  aparecer com "saída —", porque o código não chegou a ser lido.
- **Textos "HUD" e "DONE"** dos controles de toque não são traduzidos.
- **Play Protect.** Em instalações fora da loja, o Google pode perguntar se deve analisar o app.

## 10. Como reproduzir

```sh
# APK completo (runtime, SDL2, launcher). Requer o EBOOT.elf do próprio usuário.
SDL2_SOURCE=/caminho/SDL2-2.32.8 GLSLANG_SOURCE=/caminho/glslang scripts/build-android.sh

# Testes
(cd launcher && cargo test)
(cd prep && cargo test)
(cd launcher && cargo check --target x86_64-pc-windows-gnu)

# Nenhuma biblioteca do app pode se ligar ao GLES (não deve imprimir nada)
for so in build/android/jniLibs/arm64-v8a/*.so; do
  llvm-readelf -d "$so" | grep -E 'libGLES|libEGL'
done

# Instalar sem apagar dados, abrir e ler o que o renderizador usou
adb install -r app.apk
adb shell am start -n com.sonic4recomp/.LauncherActivity
adb shell run-as com.sonic4recomp cat files/sonic4.log | grep 'RSX vulkan'   # só APK de depuração
```
