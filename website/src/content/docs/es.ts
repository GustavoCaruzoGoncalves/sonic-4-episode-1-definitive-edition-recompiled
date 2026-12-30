import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const es: Docs = {
  title: "Documentación", description: "Cómo instalar, actualizar y jugar a Sonic 4 Episode I Recompiled, con controles, funciones en línea y respuestas a dudas frecuentes.",
  lead: "Lo que necesitas saber para jugar. Los documentos técnicos más profundos están en el repositorio.",
  guides: [
    { slug: "install", title: "Instalación y primer uso", description: "De la descarga al primer acto, en cada plataforma.", body: `
## Antes de empezar

Necesitas tu propia copia legal de la edición europea de *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): el \`.pkg\` de PSN y su licencia \`.rap\`. Ninguna otra edición sirve.

[Descarga el paquete de tu sistema](/download) y sigue su apartado más abajo.

## Windows

1. Ejecuta el instalador. Se instala solo para tu usuario. Con el ZIP portátil, basta con extraerlo en una carpeta.
2. Abre **Sonic 4 Recompiled** en el menú Inicio, o \`Sonic4RecompLauncher.exe\` en la carpeta.
3. Si Windows dice que falta una DLL, instala el [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** hazlo ejecutable con \`chmod +x\` y ábrelo.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Usa este en Fedora: incluye SPIRV-Cross, que el sistema no tiene.
- **Portátil:** extrae el \`tar.gz\` y ejecuta \`Sonic4RecompLauncher\`.

## Android

Abre el APK en el dispositivo y permite la instalación cuando Android lo pida. Las versiones nuevas se instalan encima de la anterior.

## Nintendo Switch

Esto es homebrew. Tu consola ya debe poder ejecutarlo; este proyecto no trata esa parte.

1. Copia la carpeta \`switch\` del ZIP a la raíz de la tarjeta SD.
2. Copia tu \`.pkg\` y tu \`.rap\` a cualquier carpeta de la tarjeta.
3. Mantén **R** al abrir cualquier juego instalado para entrar en el Homebrew Menu con toda la memoria. El Álbum no da suficiente.
4. Abre **Sonic 4 Launcher**.

## Importar el juego

1. En el launcher, elige un ZIP con el PKG y el RAP, o los dos archivos uno a uno.
2. Mantén la conexión en la primera importación. El launcher descarga archivos públicos del proyecto RPCS3, necesarios para leer el paquete. Las siguientes funcionan sin conexión.
3. Cuando termine, pulsa **Jugar**.

En Windows, Linux y Android, el launcher puede después medir tu dispositivo y elegir los gráficos.

## Dónde están tus datos

| Sistema | Carpeta |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | el almacenamiento privado de la aplicación |
| Switch | \`/switch/Sonic4Recompiled/game\` |

En Windows y Linux, desinstalar el programa conserva esta carpeta. En Android, desinstalar la aplicación borra sus datos.` },
    { slug: "update", title: "Actualización", description: "Actualiza desde el launcher o a mano, sin perder tus partidas.", body: `
El launcher busca versiones nuevas en GitHub, descarga el paquete del formato que usas y lo comprueba antes de instalarlo. Los ajustes, las partidas y el juego importado no forman parte del paquete, así que se conservan.

## Por formato

| Formato | Qué ocurre |
|---|---|
| Instalador de Windows | El launcher se cierra y abre el nuevo instalador. |
| ZIP de Windows, tar.gz de Linux | Se sustituyen los archivos y el launcher se abre de nuevo. |
| AppImage | Se sustituye el archivo. |
| .deb y .rpm | Tu sistema pide autorización. |
| Android | Android te pide que confirmes el nuevo APK. |
| Switch | Se sustituyen los archivos. Abre el launcher de nuevo. |

## Si vienes de la 1.0.0

El ZIP de Windows, el tar.gz de Linux y la versión de Switch de la 1.0.0 no pueden actualizarse solos. Hazlo a mano una vez: extrae el paquete nuevo, o copia la nueva carpeta \`switch\` encima de la anterior.

## Versiones preliminares

El launcher solo ofrece versiones estables. Las experimentales se pueden activar en sus Ajustes.

## Con RecompLauncher

Cuando el juego se abre desde RecompLauncher, las actualizaciones llegan desde allí.` },
    { slug: "controls", title: "Controles y movimientos", description: "Teclado, mandos, pantalla táctil, Drop Dash y Peel Out.", body: `
## Movimientos

Los nombres son los del mando de PlayStation 3. El juego muestra los iconos del mando que tienes en las manos.

| Movimiento | Orden |
|---|---|
| Saltar | Cruz o Círculo |
| Ataque teledirigido | salta y pulsa Cruz otra vez |
| Spin Dash | mantén Abajo y pulsa Cruz; después suelta Abajo |
| Drop Dash | salta y mantén Cuadrado hasta que Sonic aterrice |
| Peel Out | mantén Arriba y pulsa Cruz; después suelta Arriba |
| Super Sonic | Triángulo en el aire, con las siete esmeraldas y 50 anillos |

En un mando de Xbox, Cruz es A y Cuadrado es X.

## Teclado

| Tecla | Botón |
|---|---|
| Flechas | Cruceta |
| Z | Cruz |
| X | Círculo |
| A | Cuadrado |
| S | Triángulo |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | menú rápido |

## Drop Dash y Peel Out

Los dos vienen activados y ninguno estaba en el juego original. En la página Jugabilidad del launcher, **Juego original** los desactiva. Las mismas opciones están en el juego, en Ayuda y opciones, *Recomp Options*. Drop Dash también puede usar Cruz.

Los resultados logrados con cualquiera de los dos activado no entran en las clasificaciones en línea.

## Controles de movimiento

La Fase Especial tiene los controles de movimiento del original: inclina para girar el laberinto y levanta rápido para saltar. Vienen desactivados. Actívalos en el juego, en Ayuda y opciones, Ajustes, *Controles de la Fase Especial*.

Usan los Joy-Con y el Pro Controller en Switch, los sensores del propio móvil o un mando en Android, y mandos con sensores en Windows y Linux. Hasta ahora solo se han probado a mano en una Switch con los Joy-Con acoplados y en un móvil.

## Menú rápido

Se abre durante el juego, pone la fase en pausa y tiene el panel de rendimiento y la vuelta al launcher.

| Sistema | Cómo abrirlo |
|---|---|
| Windows, Linux | Esc, o Start y Select a la vez |
| Android | MENU en la pantalla, Atrás, o Start y Select a la vez |
| Switch | + y − a la vez, o MENU en la pantalla |

## Ajustes

La reasignación de botones, la zona muerta, la sensibilidad y la vibración están en el launcher. Android y Switch también tienen botones táctiles, con un editor para su posición y tamaño.` },
    { slug: "online", title: "Cuenta y funciones en línea", description: "Para qué sirve una cuenta, quién ve qué y cómo se clasifican los resultados.", body: `
La cuenta es opcional. Sin ella, o sin conexión, el juego funciona como siempre. El servidor es de este proyecto. No es PSN ni usa cuentas de PSN.

## Qué te ofrece

- Tu progreso en todos tus dispositivos. Cuando dos partidas difieren, tú eliges, y se guarda una copia de la otra.
- Tus logros en un solo lugar.
- El menú de clasificaciones del propio juego.
- Reseñas y comentarios, en el launcher y [en este sitio](/community).
- Amigos, en este sitio, en el launcher y en el juego.

## Crear una cuenta

[Créala aquí](/register) o en el launcher. Es la misma cuenta. Después confirma tu correo con el código que te enviamos: hace falta para las solicitudes de amistad, las reseñas, los comentarios y los resultados clasificados.

## Más de un jugador

En Windows, Linux y Android, un dispositivo puede guardar varias cuentas, cada una con su partida y sus logros. En Switch, cada usuario de la consola tiene los suyos.

## Amigos

Un jugador pasa a ser tu amigo al aceptar tu solicitud. Necesitas su nombre de usuario exacto. Los amigos pueden ver que estás en línea, el acto en el que estás, desde hace cuánto y cuándo jugaste por última vez. Puedes desactivar cada dato, o todos, en [tu cuenta](/account#friends).

## Clasificaciones

- Los resultados se envían mientras juegas con la sesión iniciada. Los logrados sin conexión esperan en el dispositivo.
- Los resultados logrados con Drop Dash o Peel Out activados no se clasifican.
- Salen del dispositivo de cada jugador, así que no se pueden demostrar del todo. Los inusuales esperan a un moderador.

## Qué se envía

Lo que ves en tu perfil, tu partida cuando la sincronización está activada y tus resultados. Nunca se envían archivos del juego, licencias ni claves. Consulta [privacidad](/privacy).` },
    { slug: "troubleshooting", title: "Solución de problemas", description: "Problemas conocidos y qué hacer con ellos.", body: `
## La importación falla

- Los archivos deben ser de la edición europea, \`NPEB00153\`, y el \`.rap\` debe corresponder a ese \`.pkg\`.
- La primera importación necesita conexión a internet.

## Windows dice que falta una DLL

Instala el [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## El juego no se abre en Linux

Ejecuta \`check-deps.sh\`, en la carpeta del \`tar.gz\`. Muestra lo que falta. En Fedora usa el \`.rpm\`.

## Pantalla negra en Android

Las versiones anteriores a la 1.1.0 pueden quedarse en negro en algunos móviles, visto en un chip gráfico Adreno reciente. La versión 1.1.0 lo corrige.

## El juego va lento

- Vuelve a ejecutar los gráficos automáticos en el launcher, o elige una resolución menor.
- Los móviles más baratos se quedan por debajo de 60 FPS. La velocidad del juego no cambia con los fotogramas.

## La versión de Switch se cierra o no se abre

Abre el Homebrew Menu manteniendo **R** al iniciar un juego, no desde el Álbum. Solo se probó el primer modelo (V1).

## "Error al actualizar"

El ZIP de Windows, el tar.gz de Linux y la versión de Switch de la 1.0.0 necesitan [una actualización a mano](/docs/update).

## Android rechaza la versión nueva

El nuevo APK debe tener la misma firma que el instalado. Usa solo los archivos de [las versiones de este proyecto](/download).

## ¿Sigue sin funcionar?

[Abre una incidencia](${REPO_URL}/issues) con tu dispositivo, tu versión y lo que hiciste. No adjuntes archivos del juego ni claves, por favor. También puedes preguntar en [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Preguntas frecuentes", description: "Respuestas breves sobre el juego, los archivos y el proyecto.", body: `
## ¿Es un emulador?

No. El código del juego se tradujo a C y C++ de antemano y se compiló para cada sistema. No se traduce nada mientras juegas.

## ¿Incluye el juego?

No. Necesitas tu propia copia legal: el \`.pkg\` y el \`.rap\` de la edición europea.

## ¿Es gratis?

Sí. El código del proyecto es abierto, con licencia MIT.

## ¿Es oficial?

No. Es un proyecto de fans, sin relación con SEGA, Sonic Team ni Sony.

## ¿En qué idiomas está?

En dieciséis, en el launcher y en el juego. Las traducciones que el original no tenía no han sido revisadas por hablantes nativos.

## ¿Necesito una cuenta?

No. Solo sirve para la sincronización, las clasificaciones, los amigos y la comunidad.

## ¿Pierdo mi partida al actualizar?

No. Las partidas y los ajustes se guardan aparte del programa.

## ¿Funciona en un iPhone o un Mac?

No. Hay versiones para Windows, Linux, Android y Nintendo Switch.

## ¿Hay versión para móviles Android de 32 bits?

No. Necesita un procesador ARM de 64 bits, Android 10 y Vulkan.

## ¿Puedo ayudar?

Sí. Los [pull requests y las incidencias](${REPO_URL}) son bienvenidos, y también las revisiones de las traducciones.` },
    { slug: "technical", title: "Documentos técnicos", description: "Dónde leer sobre los runtimes, el renderizador, la compilación y el servidor.", body: `
Estos documentos están en el repositorio, en inglés.

## El juego

- [Cómo compilar](${doc("BUILDING.md")})
- [Qué se ha probado y qué no](${doc("DEVELOPMENT_STATUS.md")})
- [Ritmo de los fotogramas](${doc("docs/FRAME_TIMING.md")}): cómo se separó la velocidad del juego de los fotogramas por segundo
- [60 FPS en un nivel completo](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): la pantalla de ajustes dentro del juego
- [Los archivos que necesita la importación](${doc("docs/KEYS.md")}) y por qué
- [Avisos de terceros](${doc("THIRD_PARTY_NOTICES.md")})

## El resto

- [Servidor en línea](${SERVER_REPO_URL}), en Rust
- [ps3recomp](${PS3RECOMP_URL}), el conjunto de herramientas del que nació el runtime` },
  ],
  legal: { title: "Aviso legal", description: "Sonic 4 Episode I Recompiled es un proyecto de fans independiente. Propiedad, licencias y contacto.", body: `
## Un proyecto independiente

Sonic 4 Episode I Recompiled lo hace un fan. No está afiliado, autorizado, patrocinado ni respaldado por SEGA, Sonic Team, Sony Interactive Entertainment ni Nintendo.

## Nombres y arte

*Sonic the Hedgehog* y *SEGA* son marcas de SEGA Corporation. *PlayStation* y *PS3* son marcas de Sony Interactive Entertainment. *Nintendo Switch* es una marca de Nintendo. Los demás nombres pertenecen a sus dueños.

El juego, sus personajes, su música y su arte pertenecen a SEGA. Los vídeos y las imágenes de este sitio se grabaron del proyecto y se muestran solo para presentarlo.

## Qué se distribuye

Los paquetes no contienen archivos del juego, licencias ni claves de PlayStation 3. Para jugar, cada persona usa su propia copia legal.

## Licencias

El código escrito para el proyecto tiene la [licencia MIT](${doc("LICENSE")}). Los demás componentes conservan [sus propias licencias](${doc("THIRD_PARTY_NOTICES.md")}). Las fuentes de este sitio, Kanit, Exo 2 e Inter, usan la SIL Open Font License.

## Iconos de las plataformas

Tux, la mascota de Linux, fue creado por Larry Ewing (lewing@isc.tamu.edu) con The GIMP. El robot de Android se reproduce a partir de un trabajo creado y compartido por Google y se usa según los términos de la [licencia Creative Commons 3.0 Atribución](https://creativecommons.org/licenses/by/3.0/). Los iconos de Windows y Nintendo Switch se dibujaron para este sitio y no son los logotipos de esas marcas.

## Titulares de derechos

Si algo de aquí afecta a tus derechos, [abre una incidencia](${REPO_URL}/issues).` },
  privacy: { title: "Privacidad", description: "Qué guardan este sitio y el servidor en línea sobre ti, durante cuánto tiempo y cómo borrarlo.", body: `
## Al visitar el sitio

No hay anuncios, analítica ni scripts de terceros. La lista de versiones viene de GitHub, pero la pide el servidor de este sitio, no tu navegador. Las descargas van directas a GitHub.

## Cookies

Elegir un idioma en el menú guarda la elección. Iniciar sesión crea cuatro más, todas necesarias para la sesión. Hasta entonces no hay ninguna.

| Cookie | Qué es |
|---|---|
| \`s4_lang\` | el idioma que elegiste, durante un año |
| \`s4_access\` | tu sesión, durante 15 minutos |
| \`s4_refresh\` | renueva la sesión, hasta 60 días |
| \`s4_device\` | un número aleatorio para este navegador, para que iniciar sesión de nuevo no añada otro dispositivo |
| \`s4_signed_in\` | indica a la página que hay una sesión |

Los scripts solo pueden leer la última. Cerrar sesión borra la sesión, no el idioma ni el número del dispositivo.

## Tu cuenta

La cuenta pertenece al servidor en línea del proyecto y es la misma del launcher y del juego. Este sitio no tiene base de datos propia.

| Qué se guarda | Durante cuánto tiempo |
|---|---|
| Nombre de usuario, correo, una forma protegida de la contraseña (Argon2id) | hasta que elimines la cuenta |
| Dispositivos vinculados | hasta que se quiten |
| Inicios de sesión, sin la dirección IP | 90 días |
| Partidas sincronizadas | las últimas 50, hasta que las borres |
| Logros, resultados, reseñas | hasta que los borres o elimines la cuenta |
| A qué estás jugando ahora | solo el momento presente, sin historial |
| Informes de problemas enviados desde el launcher | 180 días |

Tu correo nunca se muestra a otros jugadores. Lo que ven los amigos y los demás jugadores se elige en [tu cuenta](/account#settings).

## Borrarlo todo

En [Mi cuenta, Ajustes](/account#settings), *Eliminar mi cuenta* borra la cuenta y lo que le pertenece. Las respuestas que otras personas escribieron bajo tus comentarios se quedan, sin tu nombre ni tu texto. Se conservan los registros de moderación y de actividad de la cuenta. Las partidas de tus dispositivos no se tocan.` },
};
export default es;
