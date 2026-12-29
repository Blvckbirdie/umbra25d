# Umbra25D — Primeiros Passos e Empacotamento

## Compilação rápida (Linux / Release)
```bash
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release --output-on-failure
```

## Ferramentas principais
- `./build/release/umbra_editor_gui --scene=assets/scenes/gothic_cathedral.uscene` — Editor visual interativo (ou `--headless --out=preview.ppm`).
- `./build/release/umbra_editor_cli --validate` — Validação de cenas em CI.
- `./build/release/umbra_baker --generate-sample --backend=vulkan` — Baker 3D→2.5D.
- `./build/release/blood_song --headless-demo --stage 1 --dump-dir /tmp/bs` — Demo Blood Song.

## Instalação e pacote (CPack)
```bash
cmake --install build/release --prefix /tmp/umbra_stage
cpack --config build/release/CPackConfig.cmake -B /tmp/umbra_pkg
```

## Novo jogo a partir do template
```bash
cp -r templates/minimal_game ../meu_jogo
cmake -S ../meu_jogo -B ../meu_jogo/build -DCMAKE_PREFIX_PATH=/tmp/umbra_stage
cmake --build ../meu_jogo/build
```

## Toolchains multiplataforma (scaffolds)
- Android (requer `ANDROID_NDK_HOME`): `cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/android-arm64.cmake ...`
- iOS (requer macOS + Xcode): `cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/ios-arm64.cmake ...`
- WebAssembly (requer `EMSDK`): `cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/emscripten-wasm.cmake ...`
