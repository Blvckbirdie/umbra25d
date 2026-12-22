## Resumo

<!-- Descreva de forma clara e objetiva o problema resolvido ou a funcionalidade adicionada. -->

## Tipo de Mudança

- [ ] Correção de bug (`fix`)
- [ ] Nova funcionalidade (`feat`)
- [ ] Otimização de performance (`perf`)
- [ ] Refatoração (`refactor`)
- [ ] Shaders / Pipeline Vulkan 1.3 (`render`)
- [ ] Build / CI / Documentação (`build`, `ci`, `docs`)

## Subsistema(s) Afetado(s)

- [ ] Core / ECS / Allocators / Jobs / Profiler
- [ ] Física SoTN / Áudio SPSC
- [ ] Combate / IA / Câmera / Partículas
- [ ] glTF 2.0 / Skinning / Baker 3D→2.5D
- [ ] Vulkan 1.3 / Shaders SPIR-V / RHI
- [ ] Editor 2.5D (`umbra_editor` / `umbra_editor_cli`)
- [ ] Build System / CI / Infraestrutura

## Checklist de Engenharia

- [ ] Build **Release** (`cmake --preset release && cmake --build --preset release`) sem warnings e `ctest --preset release` 100% verde.
- [ ] Build **ASan/UBSan** (`cmake --preset debug-asan && cmake --build --preset debug-asan && ASAN_OPTIONS=detect_leaks=0 ctest --preset debug-asan`) 100% verde.
- [ ] Isolamento do editor validado (`-DUMBRA_WITH_EDITOR=OFF` compila e passa em `umbra_tests`).
- [ ] Todos os shaders GLSL 4.60 compilam e validam em SPIR-V (`glslangValidator` + `spirv-val --target-env vulkan1.3`).
- [ ] Benchmark `./build/release/umbra_bench` verificado dentro do orçamento (`Core P99 <= 4.0 ms`, zero alocações heap no hot path).
- [ ] Código formatado segundo `.clang-format` / `.editorconfig` e escopo do PR mantido enxuto.

## Evidências / Benchmarks (Opcional)

<!-- Cole aqui números antes/depois do umbra_bench, renders Vulkan ou links para issues relacionadas. -->
