# Driver gráfico (NVK)

O Vulkan do jogo no Switch é o NVK, do Mesa, adaptado por [danfromtico/mesa-switch](https://github.com/danfromtico/mesa-switch). Fixado no commit `d952058cfe717439c685856a4931bfa1f3e1e3f7` (Mesa 26.3.1).

    scripts/build-switch-nvk.sh

O script cria a imagem `sonic4-nvk-build` no Podman, segue a receita do projeto e confere se todos os objetos são AArch64. Tudo fica em `build/switch/nvk`; versões e somas vão para `build/switch/nvk/BUILD_INFO.txt`.

## Diferenças da receita original
- **Podman no lugar de Docker.**
- **`-O2` no lugar de `-O1`**: 3% menos CPU na thread de vídeo do jogo.

A opção `--driver-clang 1` de `runtime/switch/configure.py` recompila os 116 arquivos C do driver com o mesmo Clang e o mesmo perfil do jogo. O resultado está em [PERFORMANCE_60FPS_FULL_LEVEL.md](../PERFORMANCE_60FPS_FULL_LEVEL.md).

## Como é ligado ao jogo
Não há carregador Vulkan no console. `libvulkan.a` entra no próprio NRO, e o programa pede as funções por `vkGetInstanceProcAddr`. A janela é a camada nativa da libnx (`runtime/switch/src/nx_window.c`).

## Conferido no console
Os resultados estão em [VULKAN_PROBE.md](VULKAN_PROBE.md): 35 verificações sem falha, e os 19 formatos do jogo aceitos.

## Atenção
- O NVK avisa que não é uma implementação certificada.
- Não há camadas de validação no console. Erros de uso do Vulkan precisam ser procurados no PC.
- Mudar o driver ou o formato dos conjuntos de descritores invalida `pipeline.cache`. A primeira execução compila os shaders de novo.
