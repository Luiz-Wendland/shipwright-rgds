# AArch64 ELF sem dependências ausentes no BananaOS

O artefato do CI (`a4f5f0e6…`) não iniciava no RG DS Plus porque o runner
linkava bibliotecas do host. O aparelho não tem `libSDL2_net-2.0.so.0` e só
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

Exatamente sete entradas, sem RPATH/RUNPATH:

```
libSDL2-2.0.so.0            <- existe no aparelho
libGLESv2.so.2              <- existe no aparelho
libstdc++.so.6
libm.so.6
libgcc_s.so.1
libc.so.6
ld-linux-aarch64.so.1
```

## Como foi corrigido

O job `AArch64 ELF (Ubuntu ARM runner)` roda em `ubuntu-22.04` **x86_64** e
usa a toolchain cross Bootlin `aarch64--glibc--stable-2025.08-1`, baixada de
`https://toolchains.bootlin.com/downloads/releases/toolchains/aarch64/tarballs/aarch64--glibc--stable-2025.08-1.tar.xz`
e verificada por SHA-256 (`dfb47eee874eef9e8a7fc042eee4e0a183f444b6bcde6a82fef8f009918389c9`).
O runner ARM nativo (glibc 2.35, sem `arc4random`) não serve para essa
toolchain. `CC`, `CXX`, `AR`, `RANLIB`, `STRIP` e `PATH` são publicados via
`$GITHUB_ENV` para os passos seguintes.

`linux-build-deps/build-bananaos-static-deps.sh` compila **todas** as `.a` com
essa toolchain e o sysroot Bootlin — nunca com o `cc` do host — a partir das
mesmas versões públicas do build local funcional: zlib 1.3.1, bzip2 1.0.8,
libzip 1.11.3, libogg 1.3.5, libvorbis 1.3.7, opus 1.5.2, opusfile 0.12,
tinyxml2 10.0.0, nlohmann_json 3.11.3, SDL2_net 2.2.0 e libpng 1.6.47. Cada
arquivo é inspecionado (um membro `ar` é checado com `file`) para garantir que
é AArch64. As únicas bibliotecas compartilhadas vêm da imagem pública do
BananaOS v0.5.0, verificada por SHA-256
(`900177637ebcd466acf9c72ede0e5cbc2123fa3a4b8eb86cbe8c9bc33f097422`), de
onde são extraídos `libSDL2-2.0.so.0`, `libGLESv2.so.2`, EGL e as dependências
de runtime do Mesa — exatamente como `toolchain-aarch64-bananaos.cmake` faz
com `BANANA_SDL_SDK`. Nenhum ROM ou save é usado.

`CMake/bananaos-rgds-ci.cmake` aponta compiladores/sysroot para o Bootlin,
inclui o sysroot no `CMAKE_FIND_ROOT_PATH`, fixa
`CMAKE_FIND_ROOT_PATH_MODE_{LIBRARY,INCLUDE,PACKAGE}=ONLY` (com
`PROGRAM=NEVER`) e usa apenas `-Wl,-rpath-link` (link-time), nunca
`-Wl,-rpath`. `USE_OPENGLES=1` permanece.

A etapa de verificação do workflow falha se a lista ordenada de `DT_NEEDED`
não for exatamente as sete bibliotecas acima, se houver RPATH/RUNPATH, ou se o
arquivo não for um ELF AArch64. O arquivo `needed.txt` vai no artefato para
conferência.
