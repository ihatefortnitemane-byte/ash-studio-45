# ASH45 — correção parcial do transporte

Arquivos para substituir no projeto:
- `src/Engine.hpp`
- `tests/transport_pause.cpp`

## O que muda
- Pause não reinicia os instrumentos nem limpa os estados DSP/FX. Isso evita resetar vozes e linhas de delay quando o transporte é pausado e retomado.
- Retomar não chama mais `resetFx()` no caminho do botão Play.
- Ao chegar naturalmente ao fim do arranjo, o playhead e a âncora ficam na posição final, em vez de saltarem para a antiga âncora inicial.
- O teste de transporte agora cobre pausa/retomada, loop e posição ao fim da reprodução.

## Validação
- O alvo `ash_transport_pause_test` foi recompilado neste ambiente Linux e executado com sucesso.
- A compilação completa dos 21 alvos não terminou dentro do limite de execução deste ambiente.
- A aplicação JUCE completa e a compilação Windows ainda não foram validadas.

## Limitação importante
Esta alteração NÃO remove o mutex compartilhado do callback. `Engine::render()` ainda pode esperar pelo mutex e descartar um bloco. Portanto, ela não resolve os engasgos gerais relatados. A correção definitiva exige separar o estado de áudio da edição da interface e migrar mutações para comandos/estado publicado de forma segura.
