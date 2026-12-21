# Atualização — Sonic 4 Recompiled Beta

O launcher consulta as releases do GitHub, compara a versão instalada e baixa somente o artefato do formato em uso.

Antes de aplicar qualquer arquivo, o atualizador exige HTTPS e SHA-256. Um arquivo corrompido ou com checksum diferente é descartado.

## Linux

| Formato | Como atualiza |
|---|---|
| Portátil | Baixa o `.tar.gz`, verifica, substitui os binários e reinicia. |
| AppImage | Baixa o AppImage, verifica, troca o arquivo e preserva a permissão de execução. |
| `.deb` | Baixa o pacote, verifica e pede autorização (`pkexec apt-get install`). Se a autorização não estiver disponível, mostra o comando `sudo apt install …`. |
| `.rpm` | O mesmo fluxo com `dnf`. |

O atualizador não grava em diretórios protegidos sem autorização.

## Windows

- Portátil: o launcher fecha, um auxiliar troca os arquivos e reabre o programa.
- Instalado: o launcher fecha e inicia o instalador verificado. O executável em uso não se sobrescreve.

## Android

O aplicativo baixa o APK, confere SHA-256 e a assinatura, e abre o instalador do sistema. O Android pede confirmação. Se a assinatura for incompatível, a atualização para e a versão instalada permanece.

## Dados preservados

Configuração, biblioteca, saves, cache e idioma não fazem parte do pacote de atualização.
