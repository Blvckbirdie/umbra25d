# Contribuindo com o Umbra25D

Obrigado pelo interesse em contribuir com o **Umbra25D**! Este guia descreve o fluxo de desenvolvimento, padrões de código C++23, regras de performance e verificações obrigatórias antes de abrir um Pull Request.

## 1. Ambiente e Build Rápido

Requisitos mínimos em Linux (Ubuntu 24.04 recomendado):
- **CMake** >= 3.28 e **Ninja**
- **GCC 13+** ou **Clang 18+** (C++23 estrito)
- *Opcional (recomendado para Vulkan 1.3 + SPIR-V)*: `libvulkan-dev`, `glslang-tools`, `spirv-tools`, `mesa-vulkan-drivers`

```bash
# Debug com warnings rígidos e auditoria de alocações
cmake --preset debug
cmake --build --preset debug
ctest --preset debug --output-on-failure

# Debug com AddressSanitizer + UndefinedBehaviorSanitizer
cmake --preset debug-asan
cmake --build --preset debug-asan
ASAN_OPTIONS=detect_leaks=0 ctest --preset debug-asan --output-on-failure

# Release (-O3 + LTO/IPO + 19 shaders SPIR-V)
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
```

Também validamos o isolamento completo do runtime (sem código do editor):
```bash
cmake -S . -B build/no-editor -G Ninja -DCMAKE_BUILD_TYPE=Release -DUMBRA_WITH_EDITOR=OFF
cmake --build build/no-editor --target umbra_engine umbra_tests
ctest --test-dir build/no-editor --output-on-failure
```

## 2. Padrões de Código C++23

- **Padrão:** C++23 estrito (`CMAKE_CXX_EXTENSIONS OFF`), sem extensões proprietárias de compilador.
- **Zero Warnings:** Todo código novo deve compilar limpo com `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wnon-virtual-dtor` (teste localmente com `-DUMBRA_WARNINGS_AS_ERRORS=ON`).
- **Formatação & Análise Estática:** Siga `.clang-format` (estilo LLVM, 4 espaços, 100 colunas), `.editorconfig` e `.clang-tidy`.
- **Zero Dependências Frágeis:** O motor principal (`umbra_engine`) e o backend `SoftwareRefBackend` devem compilar e passar nos testes sem dependências externas obrigatórias; SDKs como Vulkan e SDL3 permanecem opcionais via `AUTO|ON|OFF`.
- **Isolamento do Editor:** Qualquer código de edição deve residir em `include/umbra/editor/`, `src/editor/` ou `apps/editor/` e nunca ser incluído por `umbra_engine`.

## 3. Orçamento de Performance e Memória

- **Hot Path Zero-Alloc:** Nenhuma alocação heap (`new`, `malloc`, crescimento de `std::vector`) durante o loop de frame de simulação/renderização. Utilize `umbra::mem::FrameArena`, `PoolAllocator<T>` ou buffers pré-reservados.
- **Orçamento de Frame Time:** O macrobenchmark `./build/release/umbra_bench` deve respeitar `Core P99 <= 4.0 ms` (100k entidades ECS + 10k corpos SpatialHash + 10k alocações FrameArena).
- **Shaders GLSL 4.60:** Qualquer `.vert`/`.frag` em `shaders/` deve compilar limpo via `glslangValidator -V --target-env vulkan1.3` e passar sem erros no `spirv-val --target-env vulkan1.3`.

## 4. Fluxo de Pull Request

1. Crie uma branch descritiva a partir de `main` (`feat/...`, `fix/...`, `perf/...`, `docs/...`).
2. Adicione ou atualize testes em `tests/test_main.cpp` cobrindo o comportamento alterado.
3. Execute `release`, `debug-asan`, `umbra_bench` e `UMBRA_WITH_EDITOR=OFF`.
4. Preencha completamente o template de Pull Request e aguarde o CI verde em GCC e Clang.
