<div align="center">

# YaMD

**Editor Markdown de desktop nativo em C99 · Typora como referência funcional**

Abra e escreva; a marcação se esconde sozinha; os arquivos continuam sendo Markdown puro.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · **Português** · [Русский](README.ru.md)

</div>

> [!WARNING]
> **Desenvolvimento inicial (v0.3.23, estado em 2027-01-01).** Há pacotes de instalação para Windows x64, macOS arm64 e Linux x86_64; edição principal, área de trabalho, exportação/importação e preferências já podem ser usadas, e a atualização automática no app suporta apenas Windows. A edição de código-fonte, os snapshots de referência, os testes de fuzzing de 100 milhões de casos e a aprovação visual de fórmulas/diagramas (M7) estão concluídos; a revisão manual com softwares de referência (M9) e a validação dos critérios de desempenho/estabilidade 1.0 ainda estão em andamento. Recursos e comportamento podem mudar.

## Download e instalação

Baixe a versão mais recente em [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest):

| Arquivo | Descrição |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Instalador para Windows 10 1809+ / 11 x64: instala em `%LOCALAPPDATA%\Programs\YaMD` (sem privilégios de administrador), cria atalho no Menu Iniciar, atalho opcional na área de trabalho e desinstalador; não registra associação para `.md` |
| `YaMD-0.3.23-win64-portable.zip` | Versão portátil do Windows: descompacte e execute `yamd.exe` diretamente |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64 (Ubuntu 20.04+ etc.): `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb` instala `/usr/bin/yamd`, entrada `.desktop` e ícones PNG/SVG |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Pacote portátil Linux x86_64: descompacte e execute `usr/bin/yamd`; inclui entrada de área de trabalho, ícones e documentação |
| `YaMD-0.3.23-macOS-arm64.dmg` | Imagem de disco macOS 12+ Apple Silicon: arraste `YaMD.app` para Aplicativos; assinado ad-hoc, clique direito → Abrir no primeiro acesso |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | Pacote portátil macOS 12+ Apple Silicon: execute `bin/yamd` ou `YaMD.app/Contents/MacOS/yamd` |

Os dois pacotes do Windows incluem `vcruntime140.dll`. A v0.1.0 não tem atualizador; a atualização para 0.3.23 é manual; a partir da 0.2.0 é possível verificar e instalar atualizações no aplicativo no Windows. Linux/macOS exigem download manual das novas versões; todos os artefatos publicados trazem digest SHA-256 para verificação.

## O que é o YaMD

YaMD é um editor Markdown de desktop escrito em C99 sobre o [CUI](https://github.com/yappologistic/CUI). Usa o Typora 1.14.18 como referência funcional e busca manter “abra e escreva, a marcação se esconde, os arquivos continuam arquivos comuns”, tratando velocidade de inicialização, uso de memória e estabilidade como requisitos rígidos.

Não embute mecanismo de navegador, não fica em segundo plano nem coleta telemetria; além de baixar uma vez para o cache local as imagens remotas referenciadas pelo documento, não faz requisições de rede (exceto verificação manual de atualizações ou atualização automática ativada). Os documentos continuam texto puro no disco; layout, cursor e seleção derivam do código-fonte, então salvar não perde formatação.

**Para**: quem escreve livros, artigos, documentação técnica e bases de conhecimento em pastas locais; quem migra do Typora sem converter arquivos nem temas; quem valoriza inicialização rápida e fluidez em documentos grandes.

**Não é para**: celular, web, sincronização em nuvem/contas, plugins com código nativo, scripts embutidos em documentos, telemetria.

## O que já funciona

| Área | Recursos entregues |
|---|---|
| Escrita | Edição WYSIWYG (estados renderizado / expandido / edição), visualização do código-fonte, modo somente leitura; pré-visualização derivada do fonte; salvamento automático, instantâneo de recuperação a cada 10 s, detecção de alterações externas e aviso de conflito antes de salvar, recuperação após falha |
| Markdown | Todos os 652 exemplos do CommonMark 0.31.2 passam; tabelas GFM, listas de tarefas, tachado, links automáticos, tagfilter; extensões Typora: Front Matter, caixas de destaque, sub/sobrescrito e realce, emoji, notas de rodapé, sumário |
| Tabelas e blocos de código | Criar/editar tabelas, navegação entre células, inserir/remover linhas e colunas, arrastar largura de coluna, reordenar linhas/colunas, barra de ferramentas ao passar o mouse e alças de arraste; realce de sintaxe em blocos cercados (30+ linguagens embutidas, sessão incremental linha a linha e processamento em segundo plano por lotes, números de linha, quebra automática, entrada e autocompletar de linguagem, gramáticas personalizadas e cores de tema) |
| Imagens | Inserir, redimensionar, atualizar referências, marcador de imagem quebrada e integração com lixeira; imagens locais e remotas em cache; PNG (Wuffs), JPEG (libjpeg-turbo), WebP, AVIF (dav1d), SVG (resvg), GIF/BMP/TGA; predefinições de upload e upload cancelável |
| Fórmulas e diagramas | Composição de fórmulas (frações, raízes, matrizes, numeração e `\ref`) e diagramas (fluxogramas, diagramas de sequência), renderizados na leitura, na exportação PDF, na exportação de imagem e na exportação HTML (SVG inline); edição interativa ainda em andamento |
| Arquivos e área de trabalho | Várias abas reordenáveis por arraste, confirmação ao fechar aba não salva, restauração de sessão e estado da janela, barra lateral com árvore de arquivos / lista de arquivos / estrutura / busca / backlinks, abertura rápida (`Ctrl+P`), nova janela, ações na árvore (novo/renomear/duplicar/lixeira/copiar caminho/mostrar no gerenciador de arquivos), linha de comando `--new` / `--reopen-file` / `--new-window` |
| Exportação e importação | Exporta HTML, PDF, imagens PNG/JPEG, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki com opções de exportação, trabalhos em segundo plano e cancelamento, recorte de seleção, menu de exportação personalizado e exportação por comando externo; importação embutida de HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile |
| Personalização e localização | Nove seções de preferências (General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts); atalhos personalizados (`keybindings.jsonc`) com detecção de conflitos; pareamento automático e pontuação inteligente; arquivos de tema em `themes/` (subconjunto CSS, cascata `<tema>.css` → `base.user.css` → `<tema>.user.css` e recarga a quente); chinês simplificado e inglês embutidos (693 cadeias), pacotes de idioma `<pasta de configuração>/lang/<id>.json` e seleção automática pelo idioma do sistema |
| Atualização automática | **Help > Check for Updates...** consulta o GitHub Releases e mostra as notas da versão, o progresso e o cancelamento; o instalador é verificado pelo resumo SHA-256 do ativo e gravado atomicamente; **Restart and Install** encerra, instala silenciosamente e reinicia (Windows). A verificação na inicialização pode ser ativada em Preferences > General (desligada por padrão) |

## Atualização automática

- A verificação na inicialização vem desligada; ative em **Preferences > General > Check for updates automatically**. Quando ativada, verifica silenciosamente ao iniciar e só avisa quando há versão mais nova; se estiver em dia ou falhar, fica em silêncio.
- Verificação manual: **Help > Check for Updates...**. A caixa de diálogo cobre verificando, em dia, nova versão (notas de versão), progresso/cancelamento do download, pronto para reiniciar e instalar, e erro com nova tentativa.
- O atualizador prefere o ativo `*setup.exe` da release e ignora o zip portátil; o ativo precisa ter resumo SHA-256 (campo `digest` do GitHub). Tamanho e SHA-256 são verificados após o download; em falha o arquivo anterior nunca é sobrescrito. Releases sem resumo são recusadas.
- A instalação silenciosa é feita por um script auxiliar PowerShell separado: espera o processo atual terminar, executa o instalador com `/S` e reabre `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`. Builds de macOS/Linux informam que a plataforma não é suportada.

## Plataformas e requisitos

| Plataforma | Estado |
|---|---|
| Windows 10 1809+ / 11 x64 | Instalador e pacote portátil; edição completa, exportação, importação e atualização automática |
| macOS 12+ (Apple Silicon) | Pacotes `.dmg` e `.tar.gz` (bundle `.app` com ícone icns); edição, exportação e importação completas; sem atualização automática |
| Linux x86_64 (Ubuntu 20.04+) | Pacotes `.deb` e `.tar.gz` (entrada de área de trabalho e ícones); edição, exportação e importação completas; sem atualização automática |

## Qualidade e verificação

- Suíte de testes: `yamd_tests` local **533 casos / 44.012 verificações, todas passando** (os números mudam durante o desenvolvimento).
- Análise: CommonMark 0.31.2 **652/652**; testes de clusters de grafemas UAX #29; 10 milhões de iterações de fuzzing de texto e 1 milhão de fuzzing do modelo de edição; imersão ASan de 24 h (86.503,7 s acumulados / 163,15 milhões de operações, sem asserções falhas nem relatórios do sanitizador).
- Desempenho: limites numéricos para inicialização a quente, primeiro quadro, edição/abertura/salvamento de documentos grandes, exportação e rolagem; ferramentas e linhas de base em `tools/bench/` e `tests/data/`.
- CI: compilação e testes em Windows MSVC, Linux GCC/Clang e macOS Clang, além de builds com sanitizadores e limites de desempenho; o fluxo de lançamento compila, verifica e envia os pacotes de desktop das três plataformas ao GitHub Releases.

São registros atuais do espaço de trabalho; veja [docs/05-nfr.md](docs/05-nfr.md) e `docs/verification/` para os critérios 1.0 e evidências.

## Princípios de projeto

1. **Os arquivos são os dados.** Documentos continuam texto puro no disco; sem banco de dados privado nem alterações que o usuário não pediu.
2. **O código-fonte é a única verdade.** Layout, cursor e seleção derivam dos deslocamentos do fonte; toda ação é uma transação de fonte reversível; salvar não perde formatação.
3. **Nunca perder ou corromper arquivos do usuário.** Segurança dos dados > recursos > desempenho > aparência.
4. **Nunca fazer esperar.** Abrir, digitar, rolar e buscar não travam quando o documento cresce; o trabalho inacabado é fatiado em segundo plano.
5. **Não sobrecarregar o sistema.** Sem processo residente nem mudança de configurações do sistema; apenas E/S local necessária e ações de rede explícitas.
6. **Medido é concluído.** Cada recurso tem testes de aceitação; cada requisito não funcional tem um limite numérico.

## Arquitetura

```text
Camada de UI        shell · editor · render · ui_cui        (única camada que chama CUI)
   ↓
Camada de núcleo    cmd · model · md · text · layout · font  (testável sem janela)
   ↓
Camada de serviços  file · workspace · io · search · config
   ↓
Camada de plataforma  Win32 · Cocoa · X11 · fontes · área de transferência
```

| Design | Abordagem | Por que importa |
|---|---|---|
| Fonte como única verdade | O modelo do documento guarda só o código; layout, cursor e seleção derivam dos deslocamentos | Sem perda de formato ao salvar; desfazer é transação de fonte; interoperável com arquivos do Typora |
| Tabela de pedaços + índice de linhas ordenado | Texto original e inserido em pedaços; índice de linhas reconstruído sob demanda após edições | Editar não desloca o documento inteiro; busca de linha logarítmica em arquivos grandes |
| Composição pela viewport | Só blocos próximos à área visível são analisados, compostos e desenhados; o resto usa alturas estimadas | Custo por quadro desacoplado do tamanho do documento |
| Análise e realce incrementais | Reanalisa apenas blocos alterados pela faixa de edição; realce de código incremental por bloco e em lotes no fundo | Latência de digitação não cresce com o documento |
| C99 + CUI | CUI para janelas, menus e abas; composição, editor e analisador próprios | Sem Chromium/Node; caminho de início e superfície de falhas controlados |
| Salvamento atômico | Arquivo temporário na mesma pasta → gravar → substituição atômica; instantâneo de recuperação periódico | Interrupções nunca corrompem o original |
| Arquitetura testável | Núcleo não chama CUI; testes injetam entrada, releem o desenho e capturam janelas ocultas | Testes de especificação, fuzzing e limites de CI automáticos |

Componentes de terceiros são fixados em `third_party/`; versões, licenças e alvos de compilação em [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Roteiro

| Marco | Estado |
|---|---|
| M0 base · M1 núcleo de texto · M2 análise Markdown | Concluído (M1 funções e verificação concluídas, aceitação final pendente) |
| M3 composição/renderização · M4 WYSIWYG · M5 arquivos/área de trabalho · M6 tabelas/código/imagens/preferências | Corpo principal concluído: composição de texto e renderização de imagens, máquina de estados de edição, caminho de comando e commit de IME, ciclos de arquivos/área de trabalho, tabelas/realce de código/interações de imagem, nove seções de preferências e i18n |
| M7 fórmulas/diagramas · M8 eficiência de edição | Núcleo M7, edição de código com prévia ao vivo, avisos de erro, snapshots (300/60), 100 milhões de fuzzing e aprovação visual humana concluídos. M8 pareamento automático e pontuação inteligente entregues |
| M9 importação/exportação · M10 personalização | Nove formatos de exportação (incluindo imagens), dez formatos de importação embutidos, exportação por comando externo, atalhos personalizados, idiomas de interface e pacotes de idioma entregues; revisão manual M9 com softwares de referência em andamento |
| M11 endurecimento e lançamento | Instalador/portátil Windows, `.app`/`.dmg` macOS, `.deb`/`.tar.gz` Linux, ícone do aplicativo/diálogo Sobre e atualização automática do Windows entregues; atualização automática Linux/macOS e demais itens de endurecimento pendentes |

## Compilar e executar

### Dependências

- CMake 3.20 ou mais recente
- Compilador C99: MSVC 2022, GCC ou Clang
- Rust 1.89+ e Cargo: compila a ABI C estática do resvg (`third_party/resvg-capi`)
- Linux: iconv (incluído na glibc)
- Não precisa de NASM/Meson/pkg-config: dav1d é compilado a partir de fontes C, libjpeg-turbo desativa SIMD e usa seu ExternalProject
- Testes precisam de fonte chinesa do sistema: Microsoft YaHei no Windows, PingFang no macOS; Linux mínimo instala `fonts-wqy-microhei` ou `fonts-noto-cjk`
- CUI e todos os decodificadores de imagem estão fixados em `third_party/`; nenhuma instalação separada ou rede necessária

### Windows (MSVC + Ninja)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Executar

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Com Ninja no Windows o binário fica em `build\bin\yamd.exe`; com geradores multi-configuração (como Visual Studio), em `build\bin\RelWithDebInfo\yamd.exe`.

Em máquinas com ruído de relógio, `YAMD_TEST_TIMING=0` mantém a saída de tempos de quadro sem veredictos de P99/quadros perdidos; `-DYAMD_BENCH_GATE=OFF` desliga os limites de desempenho; `-DYAMD_SANITIZE=ON` ativa builds com sanitizadores.

## Locais de configuração

- Configuração: `%APPDATA%\YaMD\config.jsonc` (`$XDG_CONFIG_HOME/yamd/config.jsonc` ou `~/.config/yamd/config.jsonc` no Linux/macOS; `YAMD_CONFIG` substitui)
- Pacotes de idioma: `<pasta de configuração>/lang/<id>.json`
- Temas: `<pasta de configuração>/themes/`
- Cache de imagens: padrão `<pasta de configuração>/cache/images/`, alterável nas Preferências ou em `image_cache_dir`
- Instaladores de atualização baixados: `<pasta de configuração>/updates/`

## Estrutura do projeto

```text
src/
  core/       núcleo de texto, modelo de documento, analisador Markdown, tabela de comandos, composição, fontes, fórmulas e diagramas
  service/    E/S de arquivos, configurações, temas, realce de sintaxe, decodificação/cache de imagens, importação/exportação, atualizador e SHA-256
  shell/      UI: casca da janela, editor em canvas, diálogo de atualização, preferências
  app/        ciclo de vida, abas, área de trabalho e tarefas em segundo plano
  support/    pools de memória, relógio, log, caminhos e auxiliares de plataforma
tests/        testes unitários, de integração, de especificação, de interação e fixtures
  data/       CommonMark 0.31.2, UAX #29, linhas de base de desempenho
tools/        benchmarks, conjuntos de dados, fuzzing, empacotamento de release (NSIS) e suítes de mutação
third_party/  CUI 1.6.0 e decodificadores de imagem (versões fixas)
docs/         produto, matriz de recursos, interação, arquitetura, NFR, TDD, riscos e relatórios de verificação
```

## Documentação

| Documento | Conteúdo |
|---|---|
| [01 Escopo do produto](docs/01-product-scope.md) | Público, escopo, não objetivos e diferenças documentadas em relação ao Typora |
| [02 Matriz de recursos](docs/02-feature-matrix.md) | Comparação detalhada de 159 recursos, prioridades e marcos |
| [03 Interação e layout](docs/03-interaction-layout.md) | Estrutura da janela, estados de exibição, menus e atalhos |
| [04 Arquitetura e modelo de dados](docs/04-architecture.md) | Camadas, modelo de dados, threads, lacunas do CUI, temas e extensões |
| [05 Requisitos não funcionais](docs/05-nfr.md) | Limites numéricos de inicialização, latência, memória, estabilidade e segurança |
| [06 Plano TDD](docs/06-tdd-plan.md) | Sequências vermelho-verde-refatoração e critérios de aceitação por marco |
| [07 Riscos e prioridades](docs/07-risks-and-priorities.md) | Regras de prioridade, ordem de corte, riscos e respostas |
| [Relatórios de verificação](docs/verification/) | Progresso M0–M7, cobertura, desempenho e registros de aceitação |

IDs de recurso são `FR-área-nn`, não funcionais `NFR-área-nn`, casos de teste `TC-área-nn`, marcos M0–M11. Veja [06 §6.3](docs/06-tdd-plan.md) para numeração e níveis de teste.

## Contribuir

O projeto é jovem e interfaces e documentação mudam rápido. Antes de enviar, leia [04 §4.1](docs/04-architecture.md) e [06 §6.2](docs/06-tdd-plan.md) e garanta que:

- `ctest` passe localmente;
- correções de bug incluam um teste que falha antes e passa depois;
- a camada de núcleo não chame CUI; novas chamadas de UI ao CUI ficam na camada adaptadora `ui_cui`.

## Licença

O YaMD é distribuído sob a [licença MIT](LICENSE), Copyright (c) 2026 YaMD contributors. Você pode usá-lo, modificá-lo e redistribuí-lo livremente, inclusive comercialmente, desde que as cópias mantenham o aviso de copyright e de licença. `third_party/cui/` é o CUI 1.6.0 (commit fixo `29d34e4`), também sob licença MIT; origem, versões e licenças dos demais componentes de terceiros estão em [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Referências

- [CUI](https://github.com/yappologistic/CUI): janelas, controles, canvas desenhado sob medida e interfaces de teste
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/): referências de aceitação da análise Markdown
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0: segmentação em clusters de grafemas
- [Documentação do Typora](https://support.typora.io/): referência funcional
