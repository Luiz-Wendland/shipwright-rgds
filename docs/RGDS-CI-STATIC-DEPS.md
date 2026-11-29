# AArch64 ELF sem dependências ausentes no BananaOS

O artefato do CI (`a4f5f0e6…`) não iniciava no RG DS Plus porque o runner Ubuntu
ARM linkava bibliotecas do host. O aparelho não tem `libSDL2_net-2.0.so.0` e só
tem `libzip.so.5` (o host fornece `libzip.so.4`).

## `DT_NEEDED` antes (CI, artefato `a4f5f0e6…`)

```
libSDL2-2.0.so.0
libogg.so.0
libvorbisfile.so.3
libSDL2_net-2.0.so.0        <- ausente no aparelho
libm.so.6
libzip.so.4                 <- ausente no aparelho (só existe libzip.so.5)
libz.so.1
libbz2.so.1.0
libGLESv2.so.2
libopusfile.so.0
libstdc++.so.6
libgcc_s.so.1
libc.so.6
ld-linux-aarch64.so.1
RUNPATH: /usr/local/lib:
```

## `DT_NEEDED` depois (alvo = ELF funcional montado localmente)

```
libSDL2-2.0.so.0            <- existe no aparelho
libGLESv2.so.2              <- existe no aparelho
libstdc++.so.6
libm.so.6
libgcc_s.so.1
libc.so.6
ld-linux-aarch64.so.1
(sem RPATH/RUNPATH)
```

## Como foi corrigido

`linux-build-deps/build-bananaos-static-deps.sh` compila, a partir de fontes
públicas e com o compilador nativo AArch64 do runner, versões estáticas de:
zlib 1.3.1, bzip2 1.0.8, libzip 1.11.3, libogg 1.3.5, libvorbis 1.3.7,
opus 1.5.2, opusfile 0.12, tinyxml2 10.0.0, nlohmann_json 3.11.3,
SDL2_net 2.2.0 e libpng 1.6.47 — as mesmas versões usadas pelo build local
funcional (`bananaos/build-deps-arm64.sh`).

`CMake/bananaos-rgds-ci.cmake` fixa `CMAKE_FIND_ROOT_PATH` nesse prefix e usa
`CMAKE_FIND_ROOT_PATH_MODE_{LIBRARY,INCLUDE,PACKAGE}=ONLY` (com `PROGRAM=NEVER`),
além de um `SDL2Config.cmake` reexportando o SDL2 compartilhado do host — que é
o único SDL2 que o aparelho consegue carregar. `USE_OPENGLES=1` permanece.

A etapa de verificação do workflow falha se qualquer uma das bibliotecas
host-only voltar a aparecer em `DT_NEEDED`, se houver RPATH/RUNPATH, ou se
faltarem `libSDL2-2.0.so.0` / `libGLESv2.so.2`. O arquivo `needed.txt` vai no
artefato para conferência.
