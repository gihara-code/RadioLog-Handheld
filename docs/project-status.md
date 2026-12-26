# Estado do projeto

## Marcos
- -1 acesso e diagnóstico: feito (`docs/device-testing.md`).
- 0 arquitetura e design: feito e aprovado.
- 1 fundação: WP0, WP1, WP2, WP4, WP8 commitados; WP3 (áudio) commitado.
- Em andamento: WP5 (shell da UI). Próximos: WP6 e WP7 (telas).

## Pendências para a integração e a revisão 1
- Fixtures `audio/cbr_25s.mp3` e `mp3_cortado.mp3`: manifesto diz "CBR com quadro Info; 1200000 frames", mas são MPEG-2 22050 Hz sem Info (552960 quadros).
- UBSan acusa estouro de inteiro em `third_party/dr_libs/dr_flac.h` com FLAC corrompido (só registra).
- Varredura de MP3 VBR é sob demanda (desvia da arquitetura §4).
- `architecture.md`: fonte é Apache-2.0; launcher é `RadioLog.sh`; doc é `build.md`.
- `decisions.md`: registrar as regras de exclusão mais restritas (estado complete/incomplete, só wav/mp3/flac, symlink/hardlink/`.rldel`/duplicata bloqueiam).
- `WarnActiveStale` usa relógio de parede (só informativo).
- Sem medições no aparelho até agora (exceto plataforma parada: ~0,2 % de um núcleo, 40 MB RSS, programa de exercício).
