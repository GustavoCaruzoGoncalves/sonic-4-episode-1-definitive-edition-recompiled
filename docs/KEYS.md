# Material de plataforma para importar o jogo

O Sonic 4 Recomp **não inclui chaves de PlayStation 3** no código-fonte, no
pacote Windows nem no APK.

O fluxo de importação pede somente os arquivos do próprio jogo:

- um ZIP com o PKG e o RAP correspondente; ou
- o PKG e o RAP selecionados separadamente.

O launcher, o aplicativo Android e o CLI **não pedem**, **não procuram** e
**não dependem** de um arquivo `.keys` fornecido pelo usuário. Também não
varrem o computador, instalações do RPCS3, pastas de firmware nem diretórios
pessoais em busca de material criptográfico.

## Por que o PKG e o RAP não bastam sozinhos

Um PKG retail está criptografado. O RAP de 16 bytes vira o klicensee da
licença, mas essa conversão e a decriptação do PKG/`EBOOT.BIN` usam constantes
de plataforma. Sem essas constantes a importação falha com erro explícito. O
sucesso não é simulado.

Os recompiladores públicos de PS3 resolvem isso de formas diferentes: alguns
pedem um dump já decriptado, outros invocam o RPCS3, e outros leem o
`key_vault` público do RPCS3 na hora da preparação. Este projeto usa o último
caminho.

## Como o material é obtido

Na primeira importação, o preparador baixa:

- `https://raw.githubusercontent.com/RPCS3/rpcs3/master/rpcs3/Crypto/key_vault.h`
- `https://raw.githubusercontent.com/RPCS3/rpcs3/master/rpcs3/Crypto/key_vault.cpp`

Esses arquivos-fonte ficam no cache do aplicativo. O código extrai as
constantes nomeadas em memória. Nada disso é gravado no repositório.

O cache padrão no Linux é `$XDG_CACHE_HOME/sonic4recomp/rpcs3-keyvault` para o
CLI, ou `Sonic4Recomp/Cache/rpcs3-keyvault` na pasta de dados do launcher. No
Android o cache fica no armazenamento privado do aplicativo.

A primeira importação precisa de rede. As seguintes reutilizam o cache.

## Processamento do RAP

1. O arquivo `.rap` precisa ter 16 bytes e não pode ser só zeros ou `0xFF`.
2. O nome do arquivo pode ser diferente do content ID; a validação real é
   criptográfica.
3. O RAP é convertido em klicensee com `RAP_KEY`, `RAP_PBOX`, `RAP_E1` e
   `RAP_E2`.
4. Esse klicensee decripta o `EBOOT.BIN` NPDRM e gera o sidecar
   `key.edat.rifkey`.
5. O RAP também é instalado em `exdata` para o runtime.

Um RAP incompatível falha na decriptação do EBOOT. O jogo não é marcado como
pronto.

## Runtime

O leitor EDAT/SDAT do runtime continua lendo constantes de plataforma pelo
arquivo apontado em `PS3RECOMP_KEYS_FILE`. Esse arquivo é gerado pelo próprio
aplicativo (`Cache/platform_runtime.ini` no desktop,
`platform_runtime.ini` no Android). O usuário não o seleciona.

## Segurança

- Nunca faça commit das fontes baixadas do `key_vault`, do INI gerado nem de
  qualquer arquivo de keys. O `.gitignore` exclui `*.keys`, e
  `tools/security/scan_release.py` falha se encontrar arquivos de keys ou
  valores conhecidos.
- Não anexe o material interno a relatórios de bug. A exportação de
  diagnóstico do launcher e o visualizador de log do Android não o incluem.
- Os valores nunca são escritos em logs.
