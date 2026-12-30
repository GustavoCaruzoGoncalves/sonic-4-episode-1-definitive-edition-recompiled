import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const ptPT: Docs = {
  title: "Documentação", description: "Como instalar, atualizar e jogar o Sonic 4 Episode I Recompiled, com comandos, funcionalidades online e respostas a dúvidas comuns.",
  lead: "O que precisas de saber para jogar. Os documentos técnicos mais profundos estão no repositório.",
  guides: [
    { slug: "install", title: "Instalação e primeira utilização", description: "Da transferência ao primeiro ato, em cada plataforma.", body: `
## Antes de começar

Precisas da tua própria cópia legal da edição europeia de *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): o \`.pkg\` da PSN e a licença \`.rap\` dele. Nenhuma outra edição funciona.

[Transfere o pacote do teu sistema](/download) e segue a parte correspondente abaixo.

## Windows

1. Executa o instalador. Instala só para o teu utilizador. No ZIP portátil, basta extrair para uma pasta.
2. Abre **Sonic 4 Recompiled** no menu Iniciar, ou \`Sonic4RecompLauncher.exe\` na pasta.
3. Se o Windows avisar que falta uma DLL, instala o [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** torna o ficheiro executável com \`chmod +x\` e abre-o.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./ficheiro.deb\`
- **Fedora:** \`sudo dnf install ./ficheiro.rpm\`. Usa este no Fedora: traz o SPIRV-Cross, que o sistema não tem.
- **Portátil:** extrai o \`tar.gz\` e executa \`Sonic4RecompLauncher\`.

## Android

Abre o APK no dispositivo e permite a instalação quando o Android pedir. As versões novas instalam-se por cima.

## Nintendo Switch

Esta versão é homebrew. A tua consola já precisa de correr homebrew; este projeto não trata dessa parte.

1. Copia a pasta \`switch\` do ZIP para a raiz do cartão SD.
2. Copia o teu \`.pkg\` e o teu \`.rap\` para qualquer pasta do cartão.
3. Mantém **R** premido ao abrir qualquer jogo instalado para entrares no Homebrew Menu com a memória completa. Pelo Álbum não há memória suficiente.
4. Abre o **Sonic 4 Launcher**.

## Importar o jogo

1. No launcher, escolhe um ZIP com o PKG e o RAP, ou os dois ficheiros separados.
2. Mantém-te ligado na primeira importação. O launcher transfere ficheiros públicos do projeto RPCS3, necessários para ler o pacote. As seguintes funcionam sem internet.
3. Quando terminar, carrega em **Jogar**.

No Windows, no Linux e no Android, o launcher pode então medir o dispositivo e escolher os gráficos.

## Onde ficam os teus dados

| Sistema | Pasta |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | armazenamento privado da aplicação |
| Switch | \`/switch/Sonic4Recompiled/game\` |

No Windows e no Linux, desinstalar o programa mantém essa pasta. No Android, desinstalar a aplicação apaga os dados dela.` },
    { slug: "update", title: "Atualização", description: "Atualiza pelo launcher ou à mão, sem perder os teus saves.", body: `
O launcher procura versões novas no GitHub, transfere o pacote do formato que usas e confere o ficheiro antes de instalar. Definições, saves e o jogo importado não fazem parte do pacote, por isso continuam no sítio.

## Por formato

| Formato | O que acontece |
|---|---|
| Instalador do Windows | O launcher fecha-se e abre o novo instalador. |
| ZIP do Windows, tar.gz do Linux | Os ficheiros são trocados e o launcher abre de novo. |
| AppImage | O ficheiro é trocado. |
| .deb e .rpm | O sistema pede autorização. |
| Android | O Android pede que confirmes o novo APK. |
| Switch | Os ficheiros são trocados. Abre o launcher de novo. |

## Vindo da 1.0.0

O ZIP do Windows, o tar.gz do Linux e a versão de Switch da 1.0.0 não se conseguem atualizar sozinhos. Faz à mão uma vez: extrai o pacote novo, ou copia a nova pasta \`switch\` por cima da antiga.

## Pré-lançamentos

O launcher oferece só versões estáveis. As experimentais podem ser ligadas nas Definições dele.

## Com o RecompLauncher

Quando o jogo é aberto pelo RecompLauncher, as atualizações vêm de lá.` },
    { slug: "controls", title: "Comandos e movimentos", description: "Teclado, comandos, toque, Drop Dash e Peel Out.", body: `
## Movimentos

Os nomes são os do comando de PlayStation 3. O jogo mostra os ícones do comando que estás a usar.

| Movimento | Comando |
|---|---|
| Saltar | Cruz ou Círculo |
| Ataque teleguiado | salta e carrega em Cruz outra vez |
| Spin Dash | mantém Baixo e carrega em Cruz, depois larga Baixo |
| Drop Dash | salta e mantém Quadrado até o Sonic aterrar |
| Peel Out | mantém Cima e carrega em Cruz, depois larga Cima |
| Super Sonic | Triângulo no ar, com as sete esmeraldas e 50 anéis |

No comando de Xbox, Cruz é A e Quadrado é X.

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

Os dois vêm ligados e nenhum existia no jogo original. Na página de Jogabilidade do launcher, **Fidelidade máxima** desliga ambos. As mesmas opções estão no jogo, em Ajuda e opções, *Opções do Recomp*. O Drop Dash também pode usar Cruz.

Resultados feitos com qualquer um deles ligado não entram nas classificações online.

## Controlos de movimento

O Nível Especial tem os controlos de movimento do original: inclina para girar o labirinto e puxa depressa para cima para saltar. Vêm desligados. Liga-os no jogo, em Ajuda e opções, Definições, *Controlos do Nível Especial*.

Usam os Joy-Con e o Pro Controller no Switch, os sensores do próprio telemóvel ou de um comando no Android, e comandos com sensores no Windows e no Linux. Até agora foram testados à mão só num Switch com os Joy-Con encaixados e num telemóvel.

## Menu rápido

Abre-se durante o jogo, pausa a fase e traz o painel de desempenho e o regresso ao launcher.

| Sistema | Como abrir |
|---|---|
| Windows, Linux | Esc, ou Start e Select juntos |
| Android | MENU no ecrã, Voltar, ou Start e Select juntos |
| Switch | + e − juntos, ou MENU no ecrã |

## Definições

Remapeamento, zona morta, sensibilidade e vibração ficam no launcher. Android e Switch também têm botões de toque, com um editor de posição e tamanho.` },
    { slug: "online", title: "Conta e funcionalidades online", description: "Para que serve a conta, quem vê o quê e como os resultados são classificados.", body: `
A conta é opcional. Sem ela, ou sem ligação, o jogo funciona normalmente. O servidor é deste projeto. Não é a PSN e não usa contas da PSN.

## O que ela oferece

- O teu progresso em todos os teus dispositivos. Quando dois saves são diferentes, escolhes tu, e uma cópia do outro é guardada.
- As tuas conquistas num só sítio.
- O menu de Classificações do próprio jogo.
- Avaliações e comentários, no launcher e [neste site](/community).
- Amigos, neste site, no launcher e no jogo.

## Criar uma conta

[Cria aqui](/register) ou no launcher. A conta é a mesma. Depois confirma o e-mail com o código enviado: pedidos de amizade, avaliações, comentários e resultados classificados precisam disso.

## Mais do que um jogador

No Windows, no Linux e no Android, um dispositivo pode guardar várias contas, cada uma com o próprio save e as próprias conquistas. No Switch, cada utilizador da consola tem os seus.

## Amigos

Um jogador torna-se teu amigo quando aceita o teu pedido. Precisas do nome de utilizador exato dele. Os amigos podem ver que estás online, em que ato estás, há quanto tempo, e quando jogaste pela última vez. Podes desligar cada item, ou todos, na [tua conta](/account#friends).

## Classificações

- Os resultados são enviados enquanto jogas ligado à conta. Os feitos sem internet esperam no dispositivo.
- Resultados feitos com Drop Dash ou Peel Out ligados não são classificados.
- Vêm do dispositivo de cada jogador, por isso não podem ser totalmente comprovados. Os invulgares esperam por um moderador.

## O que é enviado

O que vês no teu perfil, o teu save quando a sincronização está ligada e os teus resultados. Ficheiros do jogo, licenças e chaves nunca são enviados. Vê [privacidade](/privacy).` },
    { slug: "troubleshooting", title: "Solução de problemas", description: "Problemas conhecidos e o que fazer.", body: `
## A importação falha

- Os ficheiros têm de ser da edição europeia, \`NPEB00153\`, e o \`.rap\` tem de ser daquele \`.pkg\`.
- A primeira importação precisa de internet.

## O Windows avisa que falta uma DLL

Instala o [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## O jogo não abre no Linux

Executa \`check-deps.sh\`, na pasta do \`tar.gz\`. Lista o que falta. No Fedora, usa o \`.rpm\`.

## Ecrã preto no Android

Versões anteriores à 1.1.0 podem ficar com o ecrã preto em alguns telemóveis, o que foi visto num chip gráfico Adreno recente. A versão 1.1.0 tem a correção.

## O jogo está lento

- Refaz os gráficos automáticos no launcher, ou escolhe uma resolução menor.
- Telemóveis mais baratos ficam abaixo de 60 FPS. A velocidade do jogo não muda com a taxa de fotogramas.

## A versão de Switch fecha ou não abre

Abre o Homebrew Menu mantendo **R** premido ao iniciar um jogo, não pelo Álbum. Só o primeiro modelo (V1) foi testado.

## "A atualização falhou"

O ZIP do Windows, o tar.gz do Linux e a versão de Switch da 1.0.0 precisam de [uma atualização à mão](/docs/update).

## O Android recusa a versão nova

O novo APK tem de ter a mesma assinatura do instalado. Usa só os ficheiros dos [lançamentos deste projeto](/download).

## Ainda com problemas?

[Abre uma issue](${REPO_URL}/issues) com o teu dispositivo, a versão e o que fizeste. Não anexes ficheiros do jogo nem chaves. Também podes perguntar no [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Perguntas frequentes", description: "Respostas curtas sobre o jogo, os ficheiros e o projeto.", body: `
## É um emulador?

Não. O código do jogo foi traduzido para C e C++ com antecedência e compilado para cada sistema. Nada é traduzido enquanto jogas.

## O jogo vem junto?

Não. Precisas da tua própria cópia legal: o \`.pkg\` e o \`.rap\` da edição europeia.

## É gratuito?

Sim. O código do projeto é aberto, com licença MIT.

## É oficial?

Não. É um projeto de fã, sem ligação com a SEGA, a Sonic Team ou a Sony.

## Em que idiomas está?

Dezasseis, no launcher e no jogo. As traduções que o original não tinha não foram revistas por falantes nativos.

## Preciso de uma conta?

Não. Serve só para sincronização, classificações, amigos e comunidade.

## Perco o save ao atualizar?

Não. Saves e definições ficam separados do programa.

## Funciona no iPhone ou no Mac?

Não. Há versões para Windows, Linux, Android e Nintendo Switch.

## Há versão para telemóveis Android de 32 bits?

Não. É preciso um processador ARM de 64 bits, Android 10 e Vulkan.

## Posso ajudar?

Sim. [Pull requests e issues](${REPO_URL}) são bem-vindos, assim como revisões das traduções.` },
    { slug: "technical", title: "Documentos técnicos", description: "Onde ler sobre os runtimes, o renderizador, a compilação e o servidor.", body: `
Estes documentos ficam no repositório, em inglês.

## O jogo

- [Como compilar](${doc("BUILDING.md")})
- [O que foi testado e o que não foi](${doc("DEVELOPMENT_STATUS.md")})
- [Ritmo dos fotogramas](${doc("docs/FRAME_TIMING.md")}): como a velocidade do jogo foi separada da taxa de fotogramas
- [60 FPS numa fase inteira](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Opções do Recomp](${doc("docs/RECOMP_OPTIONS.md")}): o ecrã de definições dentro do jogo
- [Os ficheiros de que a importação precisa](${doc("docs/KEYS.md")}) e porquê
- [Avisos de terceiros](${doc("THIRD_PARTY_NOTICES.md")})

## O resto

- [Servidor online](${SERVER_REPO_URL}), em Rust
- [ps3recomp](${PS3RECOMP_URL}), o conjunto de ferramentas de onde o runtime partiu` },
  ],
  legal: { title: "Aviso legal", description: "O Sonic 4 Episode I Recompiled é um projeto independente de fã. Propriedade, licenças e contacto.", body: `
## Um projeto independente

O Sonic 4 Episode I Recompiled é feito por um fã. Não é afiliado, autorizado, patrocinado nem endossado pela SEGA, Sonic Team, Sony Interactive Entertainment ou Nintendo.

## Nomes e arte

*Sonic the Hedgehog* e *SEGA* são marcas da SEGA Corporation. *PlayStation* e *PS3* são marcas da Sony Interactive Entertainment. *Nintendo Switch* é marca da Nintendo. Outros nomes pertencem aos seus donos.

O jogo, as personagens, as músicas e a arte pertencem à SEGA. Os vídeos e imagens deste site foram gravados do projeto e aparecem só para o apresentar.

## O que é distribuído

Os pacotes não contêm ficheiros do jogo, licenças ou chaves de PlayStation 3. Para jogar, cada pessoa usa a sua própria cópia legal.

## Licenças

O código escrito para o projeto tem a [licença MIT](${doc("LICENSE")}). Outros componentes mantêm [as suas próprias licenças](${doc("THIRD_PARTY_NOTICES.md")}). Os tipos de letra deste site, Kanit, Exo 2 e Inter, usam a SIL Open Font License.

## Ícones das plataformas

O Tux, mascote do Linux, foi criado por Larry Ewing (lewing@isc.tamu.edu) com o GIMP. O robô do Android é reproduzido de trabalho criado e partilhado pelo Google, usado conforme os termos da [licença Creative Commons 3.0 Atribuição](https://creativecommons.org/licenses/by/3.0/). Os ícones de Windows e Nintendo Switch foram desenhados para este site e não são os logótipos dessas marcas.

## Titulares de direitos

Se algo aqui disser respeito aos teus direitos, [abre uma issue](${REPO_URL}/issues).` },
  privacy: { title: "Privacidade", description: "O que este site e o servidor online guardam sobre ti, durante quanto tempo, e como apagar.", body: `
## Ao visitar o site

Não há anúncios, ferramentas de análise nem scripts de terceiros. A lista de versões vem do GitHub, mas quem pergunta é o servidor deste site, não o teu navegador. Uma transferência vai diretamente ao GitHub.

## Cookies

Escolher um idioma no menu guarda a escolha. Entrar na conta cria mais quatro, todos necessários para a sessão. Até lá não há nenhum.

| Cookie | O que é |
|---|---|
| \`s4_lang\` | o idioma que escolheste, durante um ano |
| \`s4_access\` | a tua sessão, durante 15 minutos |
| \`s4_refresh\` | renova a sessão, até 60 dias |
| \`s4_device\` | um número aleatório deste navegador, para que entrar de novo não crie outro dispositivo |
| \`s4_signed_in\` | informa a página de que existe uma sessão |

Os scripts só conseguem ler o último. Sair da conta apaga a sessão, mas não o idioma nem o número do dispositivo.

## A tua conta

A conta pertence ao servidor online do projeto e é a mesma do launcher e do jogo. Este site não tem base de dados própria.

| O que é guardado | Por quanto tempo |
|---|---|
| Nome de utilizador, e-mail, uma forma protegida da palavra-passe (Argon2id) | até eliminares a conta |
| Dispositivos associados | até serem removidos |
| Entradas na conta, sem o endereço IP | 90 dias |
| Saves sincronizados | os últimos 50, até os apagares |
| Conquistas, resultados, avaliações | até apagares os dados ou a conta |
| O que estás a jogar agora | só o momento atual, sem histórico |
| Relatórios de problema enviados pelo launcher | 180 dias |

O teu e-mail nunca é mostrado a outros jogadores. O que amigos e outros jogadores veem escolhe-se na [tua conta](/account#settings).

## Apagar tudo

Em [A minha conta, Definições](/account#settings), *Eliminar a minha conta* apaga a conta e o que lhe pertence. Respostas de outras pessoas aos teus comentários continuam, sem o teu nome nem o teu texto. Os registos de moderação e de eventos da conta são mantidos. Os saves nos teus dispositivos não são afetados.` },
};
export default ptPT;
