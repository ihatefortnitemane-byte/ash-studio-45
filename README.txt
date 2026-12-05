ASH45 - remoção completa do efeito Pitch Correction

Aplicar na raiz da pasta do projeto ASH45-TESTE, mantendo as pastas:
- src/Engine.hpp
- src/Main.cpp
- src/Project.hpp
- src/FactoryPresets.hpp
- tests/fx_individual.cpp
- tests/variants.cpp
- CMakeLists.txt

O Pitch Correction foi removido da lista de efeitos, do menu de inserção,
da interface/controles, dos presets, do processamento de áudio e do estado
interno do motor (incluindo o detector e o phase vocoder).

Compatibilidade: o número antigo do efeito fica reservado no enum interno
para não deslocar os IDs dos demais efeitos em projetos antigos. Ao abrir um
projeto que contenha o antigo Pitch Correction, esse slot é convertido para
Empty; o efeito não é carregado nem processado.

Validação feita nesta sessão:
- ash_core_test: passou.
- ash_fx_individual_test: passou para todos os efeitos ativos.
- ash_variants_test: passou, incluindo teste de descarte do efeito antigo ao
  carregar um projeto.

A compilação completa da aplicação/EXE não foi concluída neste ambiente.
O build completo dos testes também para em tests/extended.cpp por um erro
pré-existente de atribuição a AudioData::operator[] (somente leitura), não
relacionado a esta remoção. Portanto, este pacote não é um EXE.
