import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const ptBR: Docs = {
  title: "Documentação", description: "Como instalar, atualizar e jogar o Sonic 4 Episode I Recompiled, com controles, recursos online e respostas a dúvidas comuns.",
  lead: "O que você precisa saber para jogar. Os documentos técnicos mais profundos estão no repositório.",
  guides: [
    { slug: "install", title: "Instalação e primeiro uso", description: "Do download ao primeiro ato, em cada plataforma.", body: `
## Antes de começar

Você precisa da sua própria cópia legal da edição europeia de *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): o \`.pkg\` da PSN e a licença \`.rap\` dele. Nenhuma outra edição funciona.

[Baixe o pacote do seu sistema](/download) e siga a parte dele abaixo.

## Windows

1. Execute o instalador. Ele instala só para o seu usuário. No ZIP portátil, basta extrair para uma pasta.
2. Abra **Sonic 4 Recompiled** no menu Iniciar, ou \`Sonic4RecompLauncher.exe\` na pasta.
3. Se o Windows avisar que falta uma DLL, instale o [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** torne o arquivo executável com \`chmod +x\` e abra.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./arquivo.deb\`
- **Fedora:** \`sudo dnf install ./arquivo.rpm\`. Use este no Fedora: ele traz o SPIRV-Cross, que o sistema não tem.
- **Portátil:** extraia o \`tar.gz\` e execute \`Sonic4RecompLauncher\`.

## Android

Abra o APK no aparelho e permita a instalação quando o Android pedir. As versões novas são instaladas por cima.

## Nintendo Switch

Esta versão é homebrew. O seu console já precisa rodar homebrew; este projeto não trata dessa parte.

1. Copie a pasta \`switch\` do ZIP para a raiz do cartão SD.
2. Copie o seu \`.pkg\` e o seu \`.rap\` para qualquer pasta do cartão.
3. Segure **R** ao abrir qualquer jogo instalado para entrar no Homebrew Menu com a memória completa. Pelo Álbum não há memória suficiente.
4. Abra o **Sonic 4 Launcher**.

## Importar o jogo

1. No launcher, escolha um ZIP com o PKG e o RAP, ou os dois arquivos separados.
2. Fique conectado na primeira importação. O launcher baixa arquivos públicos do projeto RPCS3, necessários para ler o pacote. As próximas funcionam sem internet.
3. Quando terminar, aperte **Jogar**.

No Windows, no Linux e no Android, o launcher pode então medir o aparelho e escolher os gráficos.

## Onde ficam os seus dados

| Sistema | Pasta |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | armazenamento privado do aplicativo |
| Switch | \`/switch/Sonic4Recompiled/game\` |

No Windows e no Linux, desinstalar o programa mantém essa pasta. No Android, desinstalar o aplicativo apaga os dados dele.` },
    { slug: "update", title: "Atualização", description: "Atualize pelo launcher ou à mão, sem perder seus saves.", body: `
O launcher procura versões novas no GitHub, baixa o pacote do formato que você usa e confere o arquivo antes de instalar. Configurações, saves e o jogo importado não fazem parte do pacote, então continuam no lugar.

## Por formato

| Formato | O que acontece |
|---|---|
| Instalador do Windows | O launcher fecha e abre o novo instalador. |
| ZIP do Windows, tar.gz do Linux | Os arquivos são trocados e o launcher abre de novo. |
| AppImage | O arquivo é trocado. |
| .deb e .rpm | O sistema pede autorização. |
| Android | O Android pede que você confirme o novo APK. |
| Switch | Os arquivos são trocados. Abra o launcher de novo. |

## Vindo da 1.0.0

O ZIP do Windows, o tar.gz do Linux e a versão de Switch da 1.0.0 não conseguem se atualizar sozinhos. Faça à mão uma vez: extraia o pacote novo, ou copie a nova pasta \`switch\` por cima da antiga.

## Pré-lançamentos

O launcher oferece só versões estáveis. As experimentais podem ser ligadas nas Configurações dele.

## Com o RecompLauncher

Quando o jogo é aberto pelo RecompLauncher, as atualizações vêm de lá.` },
    { slug: "controls", title: "Controles e movimentos", description: "Teclado, controles, toque, Drop Dash e Peel Out.", body: `
## Movimentos

Os nomes são os do controle de PlayStation 3. O jogo mostra os ícones do controle que você está usando.

| Movimento | Comando |
|---|---|
| Pular | Cruz ou Círculo |
| Ataque teleguiado | pule e aperte Cruz de novo |
| Spin Dash | segure Baixo e aperte Cruz, depois solte Baixo |
| Drop Dash | pule e segure Quadrado até o Sonic pousar |
| Peel Out | segure Cima e aperte Cruz, depois solte Cima |
| Super Sonic | Triângulo no ar, com as sete esmeraldas e 50 anéis |

No controle de Xbox, Cruz é A e Quadrado é X.

## Teclado

| Tecla | Botão |
|---|---|
| Setas | Direcional |
| Z | Cruz |
| X | Círculo |
| A | Quadrado |
| S | Triângulo |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | menu rápido |

## Drop Dash e Peel Out

Os dois vêm ligados e nenhum existia no jogo original. Na página de Jogabilidade do launcher, **Fidelidade máxima** desliga ambos. As mesmas opções estão no jogo, em Ajuda e Opções, *Opções do Recomp*. O Drop Dash também pode usar Cruz.

Resultados feitos com qualquer um deles ligado não entram nas classificações online.

## Controles de movimento

A Fase Especial tem os controles de movimento do original: incline para girar o labirinto e puxe rápido para cima para pular. Eles vêm desligados. Ligue no jogo, em Ajuda e Opções, Configurações, *Controles da Fase Especial*.

Eles usam os Joy-Con e o Pro Controller no Switch, os sensores do próprio celular ou de um controle no Android, e controles com sensores no Windows e no Linux. Até agora foram testados à mão só em um Switch com os Joy-Con encaixados e em um celular.

## Menu rápido

Ele abre durante o jogo, pausa a fase e traz o painel de desempenho e a volta ao launcher.

| Sistema | Como abrir |
|---|---|
| Windows, Linux | Esc, ou Start e Select juntos |
| Android | MENU na tela, Voltar, ou Start e Select juntos |
| Switch | + e − juntos, ou MENU na tela |

## Ajustes

Remapeamento, zona morta, sensibilidade e vibração ficam no launcher. Android e Switch também têm botões de toque, com um editor de posição e tamanho.` },
    { slug: "online", title: "Conta e recursos online", description: "Para que serve a conta, quem vê o quê e como os resultados são classificados.", body: `
A conta é opcional. Sem ela, ou sem conexão, o jogo funciona normalmente. O servidor é deste projeto. Ele não é a PSN e não usa contas da PSN.

## O que ela oferece

- O seu progresso em todos os seus aparelhos. Quando dois saves são diferentes, você escolhe, e uma cópia do outro é guardada.
- As suas conquistas em um só lugar.
- O menu de Classificações do próprio jogo.
- Avaliações e comentários, no launcher e [neste site](/community).
- Amigos, neste site, no launcher e no jogo.

## Criar uma conta

[Crie aqui](/register) ou no launcher. A conta é a mesma. Depois confirme o e-mail com o código enviado: pedidos de amizade, avaliações, comentários e resultados classificados precisam disso.

## Mais de um jogador

No Windows, no Linux e no Android, um aparelho pode guardar várias contas, cada uma com o próprio save e as próprias conquistas. No Switch, cada usuário do console tem os seus.

## Amigos

Um jogador vira seu amigo quando aceita o seu pedido. Você precisa do nome de usuário exato dele. Amigos podem ver que você está online, em que ato está, há quanto tempo, e quando jogou pela última vez. Você pode desligar cada item, ou todos, na [sua conta](/account#friends).

## Classificações

- Os resultados são enviados enquanto você joga conectado à conta. Os feitos sem internet esperam no aparelho.
- Resultados feitos com Drop Dash ou Peel Out ligados não são classificados.
- Eles vêm do aparelho de cada jogador, então não podem ser totalmente comprovados. Os incomuns esperam por um moderador.

## O que é enviado

O que você vê no seu perfil, o seu save quando a sincronização está ligada e os seus resultados. Arquivos do jogo, licenças e chaves nunca são enviados. Veja [privacidade](/privacy).` },
    { slug: "troubleshooting", title: "Solução de problemas", description: "Problemas conhecidos e o que fazer.", body: `
## A importação falha

- Os arquivos precisam ser da edição europeia, \`NPEB00153\`, e o \`.rap\` precisa ser daquele \`.pkg\`.
- A primeira importação precisa de internet.

## O Windows avisa que falta uma DLL

Instale o [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## O jogo não abre no Linux

Execute \`check-deps.sh\`, na pasta do \`tar.gz\`. Ele lista o que falta. No Fedora, use o \`.rpm\`.

## Tela preta no Android

Versões anteriores à 1.1.0 podem ficar com a tela preta em alguns celulares, o que foi visto em um chip gráfico Adreno recente. A versão 1.1.0 tem a correção.

## O jogo está lento

- Refaça os gráficos automáticos no launcher, ou escolha uma resolução menor.
- Celulares mais baratos ficam abaixo de 60 FPS. A velocidade do jogo não muda com a taxa de quadros.

## A versão de Switch fecha ou não abre

Abra o Homebrew Menu segurando **R** ao iniciar um jogo, não pelo Álbum. Só o primeiro modelo (V1) foi testado.

## "A atualização falhou"

O ZIP do Windows, o tar.gz do Linux e a versão de Switch da 1.0.0 precisam de [uma atualização à mão](/docs/update).

## O Android recusa a versão nova

O novo APK precisa ter a mesma assinatura do instalado. Use só os arquivos dos [lançamentos deste projeto](/download).

## Ainda com problema?

[Abra uma issue](${REPO_URL}/issues) com o seu aparelho, a versão e o que você fez. Não anexe arquivos do jogo nem chaves. Você também pode perguntar no [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Perguntas frequentes", description: "Respostas curtas sobre o jogo, os arquivos e o projeto.", body: `
## É um emulador?

Não. O código do jogo foi traduzido para C e C++ com antecedência e compilado para cada sistema. Nada é traduzido enquanto você joga.

## O jogo vem junto?

Não. Você precisa da sua própria cópia legal: o \`.pkg\` e o \`.rap\` da edição europeia.

## É gratuito?

Sim. O código do projeto é aberto, com licença MIT.

## É oficial?

Não. É um projeto de fã, sem ligação com a SEGA, a Sonic Team ou a Sony.

## Em quais idiomas está?

Dezesseis, no launcher e no jogo. As traduções que o original não tinha não foram revisadas por falantes nativos.

## Preciso de uma conta?

Não. Ela serve só para sincronização, classificações, amigos e comunidade.

## Perco o save ao atualizar?

Não. Saves e configurações ficam separados do programa.

## Funciona no iPhone ou no Mac?

Não. Há versões para Windows, Linux, Android e Nintendo Switch.

## Há versão para celulares Android de 32 bits?

Não. É preciso um processador ARM de 64 bits, Android 10 e Vulkan.

## Posso ajudar?

Sim. [Pull requests e issues](${REPO_URL}) são bem-vindos, assim como revisões das traduções.` },
    { slug: "technical", title: "Documentos técnicos", description: "Onde ler sobre os runtimes, o renderizador, a compilação e o servidor.", body: `
Estes documentos ficam no repositório, em inglês.

## O jogo

- [Como compilar](${doc("BUILDING.md")})
- [O que foi testado e o que não foi](${doc("DEVELOPMENT_STATUS.md")})
- [Ritmo dos quadros](${doc("docs/FRAME_TIMING.md")}): como a velocidade do jogo foi separada da taxa de quadros
- [60 FPS em uma fase inteira](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Opções do Recomp](${doc("docs/RECOMP_OPTIONS.md")}): a tela de configurações dentro do jogo
- [Os arquivos que a importação precisa](${doc("docs/KEYS.md")}) e por quê
- [Avisos de terceiros](${doc("THIRD_PARTY_NOTICES.md")})

## O resto

- [Servidor online](${SERVER_REPO_URL}), em Rust
- [ps3recomp](${PS3RECOMP_URL}), o conjunto de ferramentas de onde o runtime partiu` },
  ],
  legal: { title: "Aviso legal", description: "O Sonic 4 Episode I Recompiled é um projeto independente de fã. Propriedade, licenças e contato.", body: `
## Um projeto independente

O Sonic 4 Episode I Recompiled é feito por um fã. Não é afiliado, autorizado, patrocinado nem endossado pela SEGA, Sonic Team, Sony Interactive Entertainment ou Nintendo.

## Nomes e arte

*Sonic the Hedgehog* e *SEGA* são marcas da SEGA Corporation. *PlayStation* e *PS3* são marcas da Sony Interactive Entertainment. *Nintendo Switch* é marca da Nintendo. Outros nomes pertencem aos seus donos.

O jogo, seus personagens, músicas e arte pertencem à SEGA. Os vídeos e imagens deste site foram gravados do projeto e aparecem só para apresentá-lo.

## O que é distribuído

Os pacotes não contêm arquivos do jogo, licenças ou chaves de PlayStation 3. Para jogar, cada pessoa usa a sua própria cópia legal.

## Licenças

O código escrito para o projeto tem a [licença MIT](${doc("LICENSE")}). Outros componentes mantêm [as suas próprias licenças](${doc("THIRD_PARTY_NOTICES.md")}). As fontes deste site, Kanit, Exo 2 e Inter, usam a SIL Open Font License.

## Ícones das plataformas

O Tux, mascote do Linux, foi criado por Larry Ewing (lewing@isc.tamu.edu) com o GIMP. O robô do Android é reproduzido de trabalho criado e compartilhado pelo Google, usado conforme os termos da [licença Creative Commons 3.0 Atribuição](https://creativecommons.org/licenses/by/3.0/). Os ícones de Windows e Nintendo Switch foram desenhados para este site e não são os logotipos dessas marcas.

## Titulares de direitos

Se algo aqui disser respeito aos seus direitos, [abra uma issue](${REPO_URL}/issues).` },
  privacy: { title: "Privacidade", description: "O que este site e o servidor online guardam sobre você, por quanto tempo, e como apagar.", body: `
## Ao visitar o site

Não há anúncios, ferramentas de análise nem scripts de terceiros. A lista de versões vem do GitHub, mas quem pergunta é o servidor deste site, não o seu navegador. Um download vai direto ao GitHub.

## Cookies

Escolher um idioma no menu guarda a escolha. Entrar na conta cria mais quatro, todos necessários para a sessão. Até lá não há nenhum.

| Cookie | O que é |
|---|---|
| \`s4_lang\` | o idioma que você escolheu, por um ano |
| \`s4_access\` | a sua sessão, por 15 minutos |
| \`s4_refresh\` | renova a sessão, por até 60 dias |
| \`s4_device\` | um número aleatório deste navegador, para que entrar de novo não crie outro aparelho |
| \`s4_signed_in\` | informa à página que existe uma sessão |

Scripts só conseguem ler o último. Sair da conta apaga a sessão, mas não o idioma nem o número do aparelho.

## A sua conta

A conta pertence ao servidor online do projeto e é a mesma do launcher e do jogo. Este site não tem banco de dados próprio.

| O que é guardado | Por quanto tempo |
|---|---|
| Nome de usuário, e-mail, uma forma protegida da senha (Argon2id) | até você excluir a conta |
| Aparelhos vinculados | até serem removidos |
| Entradas na conta, sem o endereço IP | 90 dias |
| Saves sincronizados | os últimos 50, até você apagá-los |
| Conquistas, resultados, avaliações | até você apagar os dados ou a conta |
| O que você está jogando agora | só o momento atual, sem histórico |
| Relatórios de problema enviados pelo launcher | 180 dias |

O seu e-mail nunca é mostrado a outros jogadores. O que amigos e outros jogadores veem é escolhido na [sua conta](/account#settings).

## Apagar tudo

Em [Minha conta, Configurações](/account#settings), *Excluir minha conta* apaga a conta e o que pertence a ela. Respostas de outras pessoas aos seus comentários continuam, sem o seu nome nem o seu texto. Registros de moderação e de eventos da conta são mantidos. Os saves nos seus aparelhos não são afetados.` },
};
export default ptBR;
