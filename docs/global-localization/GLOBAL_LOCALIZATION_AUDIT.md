# Localização global do Sonic 4 Recompiled

Data: 23/12/2026. Base: `8a77a74`.

## Resumo

- O idioma escolhido no launcher agora vale para o jogo inteiro nos 16 idiomas: menus, pausa, HUD, tutoriais, avisos, resultados, manual e conquistas.
- São 187 textos. Nenhum falta em nenhum idioma ([matriz](coverage-matrix.csv)).
- O mesmo código roda em Linux, Windows e Android. O jogo original não é alterado em disco.
- Visto no jogo rodando: os 16 no Linux, pt-BR e coreano num celular Android, pt-BR no runtime Windows (via Wine). Nem todas as telas foram alcançadas (ver Limitações).
- **Nada foi instalado.** Os pacotes publicados e o runtime instalado continuam sem a mudança (ver Pendências).
- Nenhuma tradução foi revisada por falante nativo.

## Arquitetura anterior

O Sonic 4 não tem tabela de textos. Quase todo texto visível é **imagem**: texturas DDS dentro de arquivos `.AMB`, dentro de `data.cpk`, com um conjunto por idioma oficial (`_US _FR _GE _IT _SP _JP`). Não há fonte nem renderização de caracteres para trocar.

O runtime escolhia o conjunto pela variável `PS3_LANG`, que o launcher não definia no desktop; no Android o padrão era inglês. Resultado: launcher em português, jogo em inglês. As conquistas tinham um idioma próprio (`SONIC4_TROPHY_LANG`).

## Arquitetura implementada

```
idioma salvo no launcher
        │
        ▼
l10n/ (Rust, dentro do launcher)     catálogo + fontes + layout
        │  redesenha as texturas a partir do data.cpk do usuário
        ▼
Cache/l10n/<idioma>.s4lp  +  5 variáveis de ambiente
        │
        ▼
runtime (C/C++, igual nas 3 plataformas)
        ├─ s4_l10n_overlay.h   troca os trechos do data.cpk na leitura, em memória
        └─ trophy_text.h       desenha a notificação de conquista
```

- O catálogo é resolvido uma vez, antes de o jogo abrir. Durante a partida não há leitura de JSON nem busca de texto; o arquivo preparado (1,7 a 3,8 MB) fica em memória.
- Cada texto tem identificador estável, original em inglês e contexto em [`index.json`](../../l10n/catalog/index.json). As posições ficam em [`layout.txt`](../../l10n/catalog/layout.txt).
- Contrato completo, formato do arquivo e tratamento de falhas: [CONTRACT.md](CONTRACT.md).

**Por que não `Localization::get("menu.pause.resume")` no runtime:** o código do jogo nunca pede um texto, ele pede uma textura. A troca é feita onde o texto de fato existe. Os textos que o runtime desenha sozinho (notificação) são pedidos por identificador.

## Inventário de textos

| Grupo | Textos | Onde aparece |
|---|---|---|
| `title`, `msg` | 13 | Título, menu principal, avisos de gravação, carregamento, controle desconectado |
| `option`, `control` | 27 | Ajuda e opções, configurações, controles |
| `manual`, `item` | 44 | Páginas de "Como jogar" |
| `select`, `mode`, `act` | 35 | Seleção de fase, modos, nomes dos atos |
| `tutorial`, `effect`, `pause` | 10 | Durante o ato e na pausa |
| `result`, `over`, `ending` | 20 | Resultado, fim de jogo, tempo esgotado, encerramento |
| `rank`, `region` | 19 | Classificações |
| `common` | 14 | Botões e palavras repetidas |
| `trophy` | 5 | Notificação de conquista (nomes e descrições vêm do pacote de troféus) |

### Mantido como no original, de propósito

- Nomes de zonas ("SPLASH HILL ZONE"), logotipos, "SONIC" no contador de vidas, nomes da equipe nos créditos e "SONIC 4 · EPISODE I" no rodapé da notificação.
- "+5/10/15 SEC." nas esferas de tempo: fazem parte do desenho do objeto.
- "ACT" em chinês e turco, por terminologia.
- Página de licença de fontes do manual (DynaComware/CRIWARE): texto legal.

### Não alcançável nesta versão

- Tela de compra da versão de demonstração.
- Mensagens de sistema em arquivos `.MSG`: o runtime nunca as desenha.

## Cobertura dos 16 idiomas

| Idioma | Fonte dos textos | Texturas do jogo |
|---|---|---|
| en, fr, de, it, es | Versão oficial | Originais, intactas |
| ja | Versão oficial | Originais; redesenhado só o que tinha ficado em inglês |
| pt-BR, pt-PT, ru, uk, pl, zh-CN, zh-TW | Tradução do projeto | Redesenhadas sobre a base espanhola |
| nl, tr, ko | Tradução do projeto | Redesenhadas sobre a base alemã |

Na [matriz](coverage-matrix.csv), `[retail texture]` marca os textos oficiais e `MISSING` marcaria uma falta (hoje: 0). Se um texto faltar, o launcher e o jogo escrevem o identificador dele no log.

## Fontes e Unicode

| Uso | Fonte | Idiomas |
|---|---|---|
| Texto corrido | Noto Sans | Latinos e cirílicos |
| Menus | Montserrat | Latinos e cirílicos |
| Títulos | Russo One | Latinos e cirílicos |
| Tudo | Noto Sans CJK (uma variante por idioma) | ja, ko, zh-CN, zh-TW |

- Só os caracteres usados são incluídos: 1,4 MB no total. Todas têm licença OFL, registrada em `THIRD_PARTY_NOTICES.md`.
- Nada depende das fontes do sistema.
- Chinês simplificado, tradicional e japonês usam variantes próprias, porque o mesmo código Unicode tem desenho diferente em cada um.
- Um teste falha se algum caractere de algum catálogo não existir na fonte.
- Um texto longo primeiro quebra linha e depois é estreitado só naquele lugar. A fonte não é reduzida globalmente.

## Integração launcher e runtime

- Fonte única: o idioma salvo na configuração do launcher. As cinco variáveis são apagadas e reescritas a cada início; nada herdado do sistema prevalece.
- Desktop: ambiente do processo. Android: `files/bench.env`.
- Se a preparação falhar, o jogo abre em inglês (japonês oficial para ja) e o launcher **mostra um aviso** com o motivo.

## Conquistas

- Nome, descrição, "TROFÉU DESBLOQUEADO" e categoria usam `SONIC4_LANG`, o mesmo idioma do jogo. `SONIC4_TROPHY_LANG` só vale para launchers antigos.
- O histórico do launcher usa os mesmos textos.
- As condições de desbloqueio não foram alteradas.
- **Contender (#6):** continua exigindo o envio de pontuações e tempos. No launcher, o detalhe da conquista bloqueada agora explica que ela depende das classificações online originais, indisponíveis nesta versão.

## Testes realizados

| Tipo | O que foi verificado | Resultado |
|---|---|---|
| Unitário | Catálogos: identificadores, vazios, placeholders, codificação, terminologia, caracteres na fonte | 8 de 8 |
| Unitário | Descompactação, DDS, texto | 3 de 3 |
| Integração | `data.cpk` real: só os trechos previstos mudam, resultado reproduzível, reuso, idioma oficial intacto, erros | 4 de 4 |
| Integração | Launcher: idioma até o jogo nos 16 idiomas, aviso de falha, troca de idioma sem sobras, locales | 74 de 74 (1 ignorado: exige cópia do CPK Android) |
| Simulação | Conquistas: registro, textos e pacote nas três cópias do runtime; 192 pares idioma × conquista | Sem falhas |
| Compilação | Runtime Linux, Windows (completo, a partir do Linux) e Android; launchers Linux, Windows e Android | Sem erros |

### No jogo rodando

"Ferramenta" quer dizer que a tela foi forçada por uma opção de teste, não por jogo.

| Plataforma | Idiomas | Telas vistas | Como |
|---|---|---|---|
| Linux | ja, ko, nl, pl, pt-PT, ru, tr, uk, zh-CN, zh-TW e pt-BR | Aviso de gravação, título, menu, opções, controles, configurações, seleção de fase, entrada do ato, HUD, pausa | Jogo real, teclas por roteiro |
| Linux | en, es, fr, de, it | Aviso, menu, opções ou seleção de fase, mapa: textos oficiais intactos | Jogo real |
| Linux | pt-BR e pl | Fase Especial: tempo, resultado, bônus, vida extra | Jogo real |
| Linux | tr e zh-CN | "Tempo esgotado" após 10 minutos no ato | Jogo real |
| Linux | ko | Manual e créditos | Jogo real |
| Linux | ru e tr | Notificação de conquista | Ferramenta (`SONIC4_TROPHY_TEST`) |
| Android (Moto G42) | pt-BR e ko | Aviso, título, menu; em pt-BR, entrada do ato | Aparelho real, por outra sessão |
| Android (Moto G42) | pt-BR e ko | Notificação de conquista | Ferramenta, no aparelho |
| Windows (Wine) | pt-BR | Aviso, título, menu, mapa, seleção, entrada do ato, HUD, pausa | Runtime real, controle por roteiro |

Exceções: em zh-TW não foram vistas a entrada do ato e a pausa.

Abertos pelo launcher novo: ru, pt-PT, pt-BR, ja, uk, pl, zh-CN, tr, en, es, fr e de. Os demais (ko, nl, it, zh-TW) foram abertos com as mesmas variáveis, montadas pelo roteiro de teste; o teste do launcher cobre os 16.

A troca de idioma foi feita na configuração salva do launcher, entre uma abertura e outra, com os mesmos dados: cada partida abriu no idioma novo. Capturas em [`screenshots/`](screenshots/).

### Defeitos encontrados no jogo e corrigidos

- Título "Fase Especial" passava por baixo do número em uk, ru, pl, nl e pt-PT. Agora respeita a largura oficial.
- "Bônus de anéis" em polonês podia encostar em pontuações de cinco dígitos.
- Texto do Ataque Teleguiado saía do quadro em ru, uk, pl e pt-PT.
- "Voltar" encostava no botão ○; ícones de botões cortados; opções fora do centro; tela de controles vazia em ja.

### Gameplay real

Houve partidas comandadas por um roteiro de teclas, no jogo de verdade: Ato 1 de Splash Hill (sem terminar) e Fase Especial 1 até a tela de resultado, com o tempo esgotado. Nenhuma conquista foi obtida jogando durante este trabalho.

## Desempenho

| Medida | Linux | Moto G42 |
|---|---|---|
| Primeira preparação de um idioma | cerca de 0,5 s | cerca de 2 s |
| Aberturas seguintes | reaproveita | reaproveita |
| Memória extra no jogo | 1,7 a 3,8 MB | igual |

Não medi a taxa de quadros antes e depois. A troca ocorre só na leitura de arquivos.

## Plataformas

| Plataforma | Situação |
|---|---|
| Linux | Validado com o runtime real, em pasta isolada, com vídeo por software |
| Android | Validado num Moto G42 (Android 16) por outra sessão, que relatou o resultado; conferi as capturas |
| Windows | Runtime completo compilado e executado no **Wine**. Não testado num Windows de verdade |

## Limitações

- Telas ainda não vistas no jogo, só em prévia das texturas: resultado de ato comum, "FIM DE JOGO", encerramento e envio de recorde.
- Nenhuma tradução nova teve revisão de falante nativo.
- Um `.s4lp` danificado depois de preparado é recusado pelo jogo, que então usa a base (espanhol ou alemão) e registra o erro só no log do jogo.
- O launcher Windows foi verificado na compilação, não executado. O runtime Windows foi compilado com clang 18 e os cabeçalhos da Microsoft em `tools/`, usando o código recompilado (AOT) do Android; o pacote publicado foi feito por outro processo.

## Pendências

1. Autorizar a troca do runtime instalado e dos pacotes de distribuição. Os binários Linux e Windows testados estão em `build/l10n-candidate/`, com hashes.
2. Testar num Windows real.
3. Revisão por falantes nativos, começando por ko, zh-CN, zh-TW, tr e uk.
4. Ver no jogo as telas listadas em Limitações.

## Como repetir

```bash
# catálogos e sobreposição (S4_CPK: o data.cpk do seu jogo)
cd l10n && S4_CPK=/caminho/data.cpk cargo test --release --features tool
# matriz de cobertura
cargo run --release --features tool -- matrix ../docs/global-localization/coverage-matrix.csv
# prévia de todas as texturas de um idioma
cargo run --release --features tool -- preview /caminho/data.cpk ko /tmp/previa-ko
# launcher e conquistas
cd ../launcher && cargo test --lib
cd .. && python3 tools/test_trophies.py && python3 tools/audit_trophy_i18n.py
```
