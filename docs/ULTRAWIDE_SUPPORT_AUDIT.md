# Suporte ultrawide: auditoria e implementação

Data: 23/12/2026. Alvo: Sonic 4 Episode I (NPEB00153), runtimes Linux, Windows e Android.

## Resultado

O jogo passa a desenhar na proporção real da tela, de 16:9 até 32:9. Em telas mais largas aparece mais cenário nas laterais, com a mesma escala vertical e sem esticar. Em 16:9 a apresentação é a original. A lógica é a mesma nas três plataformas.

| Plataforma | Compila e liga | Execução real |
|---|---|---|
| Linux (Vulkan) | sim | 16:9, 18:9, 19.5:9, 20:9, 21:9 (duas resoluções) e 32:9, em menus e fases |
| Linux (OpenGL) | sim | 21:9 e redimensionamento |
| Android (Vulkan) | sim, com APK de depuração | Moto G42, 2400×1080 (20:9). A última correção foi compilada, mas não reinstalada no aparelho (ver "Limitações") |
| Windows (Vulkan) | sim, por compilação cruzada | parcial: roda no Wine até o aviso de salvamento. **Menus e fases não foram validados** |

Os runtimes já instalados não mudam sozinhos: é preciso recompilar. `build/linux-runtime-aot` não foi substituído.

## Arquitetura encontrada

O motor do jogo é paramétrico. A largura fixa está em poucos pontos.

| O quê | Onde | Observação |
|---|---|---|
| Estrutura de vídeo | `0x3C98B8` | `+0x00` largura da superfície, `+0x20` largura lógica (1280), `+0x28` aspecto |
| Constantes de inicialização | `0x32A678` (1280), `0x32A67C` (1920), `0x32A688` (16/9) | usadas só por `001459CC`, que cria as superfícies |
| Projeção 2D | `001F02B4` → `0015BB2C` | ortográfica, 0..1280 × 720..0 |
| Âncoras 2D | `001EDAC4`, `001EDC60`, `001EDDFC` | esquerda, direita, centro, esticado e sem âncora |
| Câmeras | vetor em `0x3C49FC` | a câmera 0 segue a ação; 2 a 5 são camadas de paralaxe. Tudo é projetado com a câmera 0 |
| Matrizes por quadro | `000CFE54` | cada câmera guarda uma cópia do aspecto em `+0x23C` |
| Recorte de objetos | `000C2E6C` | retângulo fora do qual objetos não são processados |
| Blocos do cenário | `000BA364` | quantidade de blocos desenhados por camada |
| Mapa-múndi | `0015BB2C` e `0015BBB0` | panorama pintado exatamente em 16:9 |
| Fundo da fase especial | `0015C778` | escala da matriz do fundo |

`+0x20` precisa continuar em 1280. Só a simulação o lê (limites de rolagem e chegada), nunca o desenho.

Vulkan no PC e no Android usa o mesmo backend, em cópias separadas por runtime. No Android, a extensão da swapchain já é a área real da superfície em modo imersivo, inclusive sob o recorte da câmera.

## Decisões técnicas

**Cinco tamanhos separados** (`display_layout.h`): saída, referência (1280×720), superfície interna, viewport e área segura. O cálculo é puro, sem API gráfica nem memória do jogo, e por isso é testável.

**Ganchos aplicados na compilação.** `apply_guest_hooks.py` gera cópias dos arquivos PPU que contêm as funções interceptadas. O AOT verificado não é alterado, então os hashes continuam válidos.

**Só o desenho muda.** Posição da câmera, física, colisão e limites de rolagem continuam os do jogo.

**Fim da fase.** Uma imagem mais larga passaria da borda do mapa. Nesse caso a projeção é deslocada, não a câmera. As camadas de paralaxe recebem o deslocamento na matriz de visão.

**Paralaxe nas bordas.** Cada camada usa a regra do próprio jogo (`000B917C`), com a meia largura da imagem larga (`dl_layer_centre`). Enquanto o cenário está parado na borda, as camadas também ficam. A versão anterior usava uma aproximação que fazia o fundo andar sozinho nos primeiros passos.

**Fundo 3D (céu, mar, cenário distante).** As nove rotinas que o desenham (`000BCD40` a `000BE920`) pulam trechos em que os blocos cobrem a tela 16:9 inteira. Em imagem larga sobrava uma faixa preta ao lado dos blocos. Agora uma peça só é pulada quando as janelas 16:9 das duas pontas da imagem larga também a pulariam.

**Estratégia por tipo de cena:**

| Cena | Tratamento |
|---|---|
| Fases, chefes, título | campo de visão horizontal ampliado |
| Mapa-múndi | ampliação uniforme até cobrir a largura (corta em cima e embaixo): não há arte além das bordas |
| Fase especial | campo ampliado, com o fundo escalado para cobrir |
| Mais estreito que 16:9 (4:3, 16:10) | composição original com barras em cima e embaixo |
| Acima de 32:9 | limitado a 32:9, por causa do teto de 4096 pixels das superfícies RSX |

**Interface.** Continua a correção que o próprio jogo fazia de 4:3 para 16:9: esquerda e direita acompanham as bordas, o centro fica no centro, faixas ocupam a largura toda.

**Área segura.** No Android, os recortes laterais chegam por `WindowInsets` e afastam apenas os elementos ancorados à esquerda e à direita.

**Opções do launcher.** Em Gráficos, "Suporte a Ultrawide" vem ativado e fica salvo em `launcher_config.toml` (`ultrawide`). Ativado, o runtime recebe `PS3RECOMP_ASPECT_RATIO=auto` e usa a tela toda; desativado, recebe `16:9`, a imagem original. A opção só se aplica à proporção "Automático": 16:9, 4:3 e esticado mantêm o significado anterior.

## Arquivos

Novos, em `runtime/common/ultrawide/`:

| Arquivo | Papel |
|---|---|
| `display_layout.c/.h` | cálculos de proporção, viewport e posição |
| `ultrawide.c/.h`, `ultrawide_state.h` | estado entre os backends e os ganchos |
| `guest_hooks.cpp` | ganchos nas funções do jogo |
| `apply_guest_hooks.py`, `Ultrawide.cmake` | integração com a compilação |
| `tests/` | testes automatizados |

Alterados, com adições pequenas:

- `runtime/{linux,windows,android}/ps3-native/CMakeLists.txt` e `cmake/NativeModule.cmake`
- `rsx_vulkan_backend.c` nos três runtimes
- `rsx_opengl_backend.c` no Linux e no Windows
- `runtime/android/ps3-native/src/android_sdl_main.cpp`
- `android/app/src/main/java/com/sonic4recomp/Sonic4Activity.java`

Vários desses arquivos já tinham alterações não commitadas de outros trabalhos, que foram preservadas.

## Testes

**Automatizados.** `ctest -R ultrawide`: 2 de 2 passam. O teste de layout faz 23.067 verificações e cobre as oito resoluções pedidas, a posição da interface e o redimensionamento.

**ps3recomp embutido.** 48 de 60 testes passam. As falhas são erros de ligação, por símbolos ausentes sem relação com esta mudança (como `spu_lv2_receive_event`), testes que não chegaram a rodar e `mmapper_hle_heap`. Não foi feita uma execução de referência sem esta mudança para comparar.

**Execução real no Linux:**

| Verificação | Resultado |
|---|---|
| 16:9 contra o runtime anterior | as 8 estruturas de câmera são idênticas byte a byte no início da fase, exceto um campo (`+0x2CC` da câmera 6), que também diferiu entre duas execuções do runtime novo |
| Oito resoluções pedidas | mapa, fase e pausa corretos |
| Menus em 21:9 | ajuda, controles, opções, créditos, classificações e diálogos corretos |
| Zonas em 21:9 | fases das quatro zonas e da final sem áreas vazias |
| Chefes e fases especiais | 5 chefes e 4 fases especiais corretos |
| Fim da fase, 16:9 contra 21:9 | mesma posição de câmera e mesmos limites |
| Redimensionar jogando, em pausa, no título e no mapa | proporção acompanha, sem distorção |
| Tela cheia e volta | correto |

**Defeito encontrado e corrigido na validação final.** Ao redimensionar a janela dentro de uma fase, o HUD acompanhava, mas o cenário mantinha o aspecto antigo e ficava esticado, com uma faixa preta ao voltar para 16:9. A causa era a cópia do aspecto em cada câmera. O mesmo ocorria com o jogo pausado, quando as matrizes não são refeitas. Os dois casos foram corrigidos e testados de novo.

**Moto G42.** O log mostra `output 2400x1080 -> aspect 2.2222, viewport 2400x1080+0+0`. Menu, mapa, seleção de atos, fase, pausa e retorno do segundo plano estão corretos, e o HUD fica fora do recorte da câmera.

## Revisão de 23/12/2026: fundos e engasgo inicial

Linux, NVIDIA, Splash Hill ato 1:

| Verificação | Antes | Depois |
|---|---|---|
| Camadas com o cenário parado na borda, 21:9 | andavam (camada 2: 201 → 356) | paradas |
| Céu ao entrar nos trechos quadriculados (câmera em 5475, 8075 e ~14995), 21:9 | faixa preta lateral | céu desenhado |
| As mesmas posições em 16:9 (só a primeira faixa) | sem defeito | sem defeito |
| Árvores do fundo na borda esquerda, 29:9 (3440×1080, câmera em ~720) | faltavam colunas de blocos | completas, também em 21:9 e 32:9 |
| Céu e nuvens nos primeiros passos, 21:9, com o chão parado na borda | deslizavam ~270 px | parados; depois andam com as árvores distantes |
| Maior intervalo entre quadros nos 5 s iniciais de caminhada, sem nenhum cache | 184 ms | 17 a 19 ms (4 execuções) |

**Céu.** O fundo 3D usa só a câmera 1. Ela recebia o mesmo deslocamento lateral que mantém a imagem dentro da fase perto das bordas, e o céu deslizava contra o chão. Agora a câmera 1 não é deslocada, e a posição do fundo segue a imagem larga.

**Engasgo.** Os shaders eram traduzidos (HLSL → SPIR-V, até 40 ms cada) no quadro em que apareciam pela primeira vez. O runtime já sabia prepará-los antes do jogo (`rsx_prep.h`), mas o launcher não ligava o recurso. Agora liga, junto com o cache de pipelines no Vulkan, e entrega uma lista inicial com os 42 pipelines gravados do título ao fim do ato 1 (`launcher/assets/shader-seed.bin`). A preparação levou cerca de 1,1 s na primeira execução. Shaders de outras fases são gravados na primeira vez em que aparecem e preparados nas execuções seguintes.

No OpenGL o preparo usa a mesma lista inicial e grava a sua própria (`shaders-gl.bin`), separada da do Vulkan (`shaders.bin`). Medição no Linux, 1280×720, sem cache do driver, nos primeiros passos da Splash Hill 1:

| Compilação em OpenGL | Antes | Depois |
|---|---|---|
| No próprio quadro (modo usado no Windows) | 8 shaders novos, travadas de 18 a 191 ms | nenhum shader novo, nenhuma travada |
| Em segundo plano (padrão no Linux) | pelo menos 897 desenhos pulados até o fim da caminhada | nenhum desenho pulado |

O preparo levou de 1,3 a 2,1 s na abertura. No Windows o código compila, mas não foi executado.

A lista precisa ser regravada quando `rsx_vp_decompiler.c` ou `rsx_fp_decompiler.c` mudar (`scripts/make-shader-seed.py`); um teste do launcher avisa.

## Limitações

1. **Windows.** Falta validar menus e fases em um Windows real. No Wine, o runtime detectou 2.3333, abriu a janela 1680×720 e acompanhou o redimensionamento, mas não foi possível passar do aviso de salvamento por entrada automatizada. O executável de teste `ps3-native-rsx` não liga, por símbolos `ps3_native_prx_*` ausentes.
2. **Android.** A correção de redimensionamento entrou depois dos testes no aparelho, que foi desconectado. Ela só atua quando a proporção muda com o jogo aberto, o que não ocorre em um celular comum em paisagem. A rotação de 180° não foi testada.
3. **Objetos ativam antes.** Com a área visível maior, inimigos e objetos começam a agir um pouco antes do que em 16:9. É consequência de estarem visíveis.
4. **Chefes.** As paredes invisíveis da arena continuam na largura original, e em 21:9 vê-se cenário além delas.
5. **Nitidez.** A superfície interna é criada na abertura. Abrir em 16:9 e depois alargar a janela mantém a proporção correta, mas com menos nitidez horizontal até reiniciar o jogo.
6. **Água do mapa no Android.** Aparecem listras horizontais também em modo 16:9, com esta mudança inativa, e não aparecem no PC. A causa não foi investigada.
7. **Controles de toque.** O direcional cobre parte do contador de vidas.

## Evidências

Capturas reais, em `docs/evidence/ultrawide/`. Essa pasta é ignorada pelo Git porque contém arte do jogo.

| Arquivos | Conteúdo |
|---|---|
| `linux-1920x1080-ANTES-*` | runtime anterior, em 16:9 |
| `linux-1920x1080-*`, `linux-2400x1080-*`, `linux-2560x1080-*`, `linux-3440x1440-*` | menu, mapa, atos, fase e pausa |
| `linux-2160x1080-fase`, `linux-2340x1080-fase` | 18:9 e 19.5:9, feitas antes da correção de redimensionamento, que não altera uma janela de tamanho fixo |
| `linux-21x9-*` | Lost Labyrinth, fase do chefe de Splash Hill (antes de ele aparecer) e fase especial |
| `janela-*` | redimensionamento durante a pausa e 4:3 |
| `android-motog42-*` | Moto G42, incluindo o modo 16:9 |
| `windows-wine-1680x720-aviso` | executável Windows no Wine |

As capturas do Linux, exceto `janela-*`, vêm da imagem interna do jogo na resolução indicada. As de janela e as do telefone são da tela.

## Como compilar

Não há opção nova: a compilação normal de cada runtime inclui o suporte. Para rodar os testes, use `ctest -R ultrawide` no diretório de compilação do Linux.
