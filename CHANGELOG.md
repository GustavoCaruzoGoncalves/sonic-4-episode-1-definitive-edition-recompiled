# Changelog

## 0.9.0-beta.1 — Beta

Primeira distribuição pública Beta. O projeto saiu da fase Alpha.

### Novidades

- Identificação Beta em launcher, Android, pacotes e documentação.
- Importação somente com PKG + RAP (ZIP ou arquivos separados). Nenhum arquivo `.keys` é pedido, procurado ou exigido.
- Linux: versão portátil, AppImage, `.deb` e `.rpm`, com entrada no menu de aplicativos.
- Windows: ZIP portátil e instalador por usuário.
- Android: APK ARM64 com verificação de atualização, checksum e assinatura.
- Atualizador integrado escolhe o artefato do formato instalado, verifica SHA-256 e preserva dados do usuário.

### Correções

- O launcher não depende mais de um arquivo de chaves selecionado pelo usuário.
- Dados pessoais (configuração, biblioteca, saves, cache e idioma) ficam fora do diretório de instalação.

### Problemas conhecidos

- Esta é uma versão Beta, ainda em desenvolvimento.
- Apenas a edição EU (`NPEB00153`) é suportada.
- Recursos online / PSN não funcionam.
- A primeira importação precisa de rede para obter as fontes públicas do `key_vault` do RPCS3.
- Atualizações `.deb` / `.rpm` pedem autorização do gerenciador de pacotes.
- No Android, uma APK assinada com outra chave não pode atualizar a instalação existente; o aplicativo não desinstala a versão anterior.

## 0.1.0-alpha.5 e anteriores

Versões Alpha de desenvolvimento. Consulte as releases antigas no GitHub.
