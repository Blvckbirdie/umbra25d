# Política de Segurança — Umbra25D

## Versões Suportadas

| Versão | Suporte de Segurança |
| :--- | :---: |
| `0.1.x` (`main`) | Sim |

## Como Reportar uma Vulnerabilidade

**Não abra issues públicas para vulnerabilidades de segurança.**

Por favor, utilize o canal privado de **GitHub Security Advisories** do repositório:
- Acesse `https://github.com/Blvckbirdie/umbra25d/security/advisories/new` e envie os detalhes completos.

Inclua no relato:
1. Descrição clara do problema e impacto potencial (ex.: leitura/escrita fora dos limites, negação de serviço por arquivo malformado, estouro de inteiro).
2. Arquivo de entrada mínimo ou passos para reprodução (ex.: `.glb`, `.gltf`, `.uscene` ou shader SPIR-V).
3. Comando/preset utilizado (preferencialmente com `debug-asan` e stack trace do ASan/UBSan).

Nosso objetivo é acusar recebimento em até **72 horas** e fornecer avaliação ou correção coordenada assim que confirmada a reprodução.

## Escopo Prioritário de Segurança

Como um motor de jogos nativo em C++23 com parsers próprios *zero-deps*, damos atenção especial ao tratamento seguro de entradas não confiáveis em:

- **Parser/Loader glTF 2.0 & GLB (`src/assets/GltfLoader.cpp`)**: validação de cabeçalhos binários GLB, comprimentos de chunks, índices de `bufferView`/`accessor`, bounds de vértices/pesos de skinning e prevenção de *integer overflow*.
- **Serializador de Cenas `.uscene` (`src/scene/SceneSerializer.cpp`)**: validação de sintaxe, limites numéricos e sanitização de propriedades carregadas de disco.
- **Editor CLI & Documentos (`src/editor/EditorDocument.cpp`)**: validação de arquivos de cena, limites de pilha Undo/Redo e caminhos de exportação.
- **Carregamento de Shaders SPIR-V (`src/rhi/VulkanBackend.cpp`)**: verificação de tamanho múltiplo de 4 bytes, magic number SPIR-V e validação prévia via `spirv-val`.

## Verificação Contínua com Sanitizers

O pipeline de CI executa continuamente o preset `debug-asan` (`-fsanitize=address,undefined -fno-omit-frame-pointer`) sobre toda a suíte `umbra_tests` (7.429 verificações). Contribuições que toquem parsers ou gerenciamento de memória devem ser validadas localmente com:

```bash
cmake --preset debug-asan && cmake --build --preset debug-asan
ASAN_OPTIONS=detect_leaks=0 ctest --preset debug-asan --output-on-failure
```

Para detecção de *data races* no Job System e fila SPSC de áudio, utilize também `-DUMBRA_SANITIZER=TSAN`.
