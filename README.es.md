<div align="center">

# YaMD

**Editor Markdown de escritorio nativo en C99 · Typora como referencia funcional**

Abre y escribe; las marcas se ocultan solas; los archivos siguen siendo Markdown puro.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · **Español** · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **Desarrollo temprano (v0.3.23, estado a 2027-01-01).** Hay paquetes de instalación para Windows x64, macOS arm64 y Linux x86_64; la edición principal, el espacio de trabajo, la exportación/importación y las preferencias ya se pueden usar, y la actualización automática en la app admite solo Windows. La edición de código fuente, las instantáneas de referencia, las pruebas de fuzzing de 100 millones de casos y la aprobación visual de fórmulas/diagramas (M7) están completas; siguen en curso la revisión manual con software de referencia (M9) y la validación de los objetivos de rendimiento/estabilidad de 1.0. Las funciones y el comportamiento pueden cambiar.

## Descarga e instalación

Descarga la última versión desde [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest):

| Archivo | Descripción |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Instalador para Windows 10 1809+ / 11 x64: instala en `%LOCALAPPDATA%\Programs\YaMD` (sin permisos de administrador), crea acceso directo en el menú Inicio, acceso directo opcional en el escritorio y desinstalador; no registra asociación con `.md` |
| `YaMD-0.3.23-win64-portable.zip` | Versión portable de Windows: descomprime y ejecuta `yamd.exe` directamente |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64 (Ubuntu 20.04+ etc.): `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb` instala `/usr/bin/yamd`, la entrada `.desktop` y los iconos PNG/SVG |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Paquete portable Linux x86_64: descomprime y ejecuta `usr/bin/yamd`; incluye entrada de escritorio, iconos y documentación |
| `YaMD-0.3.23-macOS-arm64.dmg` | Imagen de disco macOS 12+ Apple Silicon: arrastra `YaMD.app` a Aplicaciones; firmado ad-hoc, clic derecho → Abrir en el primer inicio |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | Paquete portable macOS 12+ Apple Silicon: ejecuta `bin/yamd` o `YaMD.app/Contents/MacOS/yamd` |

Ambos paquetes de Windows incluyen `vcruntime140.dll`. v0.1.0 no tiene actualizador, así que pasar a 0.3.23 es manual; desde 0.2.0 las actualizaciones se pueden comprobar e instalar en la aplicación en Windows. Linux/macOS requieren descargar manualmente las versiones nuevas; todos los recursos publicados incluyen un resumen SHA-256 para verificar.

## Qué es YaMD

YaMD es un editor Markdown de escritorio escrito en C99 sobre [CUI](https://github.com/yappologistic/CUI). Toma Typora 1.14.18 como referencia funcional y busca conservar «abrir y escribir, las marcas se ocultan solas, los archivos son archivos normales» mientras trata la velocidad de arranque, el uso de memoria y la estabilidad como requisitos estrictos.

No incluye motor de navegador, no permanece en segundo plano ni recopila telemetría; aparte de descargar una vez al caché local las imágenes remotas referenciadas por un documento, no hace peticiones de red (salvo comprobar actualizaciones manualmente o con actualización automática activada). Los documentos siguen siendo texto plano en disco; el diseño, el cursor y la selección se derivan del código fuente, así que guardar no pierde formato.

**Para**: quienes escriben libros, artículos, documentación técnica y bases de conocimiento en carpetas locales; quienes migran de Typora sin convertir archivos ni temas; quienes valoran el arranque rápido y la fluidez en documentos grandes.

**No para**: móvil, web, sincronización en la nube/cuentas, plugins con código nativo, scripts incrustados en documentos, telemetría.

## Qué funciona hoy

| Área | Capacidades entregadas |
|---|---|
| Escritura | Edición WYSIWYG (estados render / expandir / editar), vista de código, modo solo lectura; vista previa derivada del código; autoguardado, instantánea de recuperación cada 10 s, detección de cambios externos y aviso de conflicto antes de guardar, recuperación tras cierre inesperado |
| Markdown | Los 652 ejemplos de CommonMark 0.31.2 pasan; tablas GFM, listas de tareas, tachado, enlaces automáticos, tagfilter; extensiones Typora: Front Matter, avisos, subíndice/superíndice y resaltado, emoji, notas al pie, índice |
| Tablas y bloques de código | Crear/editar tablas, navegación entre celdas, añadir/eliminar filas y columnas, arrastrar ancho de columna, reordenar filas/columnas, barra de herramientas al pasar el ratón y tiradores; resaltado de sintaxis en bloques cercados (30+ lenguajes integrados, sesión incremental línea a línea y cálculo en segundo plano por fragmentos, números de línea, ajuste de línea, entrada y autocompletado del lenguaje, gramáticas personalizadas y colores de tema) |
| Imágenes | Insertar, cambiar tamaño, actualizar referencias, marcador de imagen rota e integración con papelera; imágenes locales y remotas en caché; PNG (Wuffs), JPEG (libjpeg-turbo), WebP, AVIF (dav1d), SVG (resvg), GIF/BMP/TGA; preajustes de subida y subida cancelable |
| Fórmulas y diagramas | Composición de fórmulas (fracciones, raíces, matrices, numeración y `\ref`) y diagramas (diagramas de flujo y de secuencia), dibujados en lectura, exportación PDF, exportación de imagen y exportación HTML (SVG en línea); la edición interactiva sigue en desarrollo |
| Archivos y espacio de trabajo | Varias pestañas reordenables, confirmación al cerrar pestañas sin guardar, restauración de sesión y estado de ventana, barra lateral con árbol de archivos / lista de archivos / esquema / búsqueda / enlaces entrantes, apertura rápida (`Ctrl+P`), ventana nueva, acciones del árbol (nuevo/renombrar/duplicar/papelera/copiar ruta/mostrar en el explorador), línea de comandos `--new` / `--reopen-file` / `--new-window` |
| Exportación e importación | Exporta HTML, PDF, imágenes PNG/JPEG, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki con opciones de exportación, trabajos en segundo plano y cancelación, recorte de selección, menú de exportación personalizado y exportación por comando externo; importación integrada de HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile |
| Personalización y localización | Nueve secciones de preferencias (General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts); atajos personalizados (`keybindings.jsonc`) con detección de conflictos; emparejamiento automático y puntuación inteligente; archivos de tema en `themes/` (subconjunto CSS, cascada `<tema>.css` → `base.user.css` → `<tema>.user.css` y recarga en caliente); chino simplificado e inglés integrados (693 cadenas), paquetes de idioma `<carpeta de configuración>/lang/<id>.json` y selección automática según el idioma del sistema |
| Actualización automática | **Help > Check for Updates...** comprueba GitHub Releases y muestra las notas de la versión, el progreso y la cancelación; el instalador se verifica con el resumen SHA-256 del activo y se escribe de forma atómica; **Restart and Install** sale, instala en silencio y reinicia (Windows). La comprobación al arrancar se activa en Preferences > General (desactivada por defecto) |

## Actualización automática

- La comprobación al arrancar está desactivada por defecto; actívala en **Preferences > General > Check for updates automatically**. Activada, comprueba en silencio al arrancar y solo avisa si hay una versión más nueva; si ya está al día o falla, no molesta.
- Comprobación manual: **Help > Check for Updates...**. El diálogo cubre comprobando, al día, nueva versión (con notas), progreso/cancelación de descarga, listo para reiniciar e instalar, y error con reintentar.
- El actualizador prefiere el activo `*setup.exe` de la release e ignora el zip portable; el activo debe llevar un resumen SHA-256 (campo `digest` de GitHub). Se verifican tamaño y SHA-256 tras la descarga; si falla, nunca se sobrescribe el archivo anterior. Las releases sin resumen se rechazan.
- La instalación silenciosa la realiza un script auxiliar de PowerShell independiente: espera a que termine el proceso actual, ejecuta el instalador con `/S` y relanza `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`. Las compilaciones de macOS/Linux indican que la plataforma no está disponible.

## Plataformas y requisitos

| Plataforma | Estado |
|---|---|
| Windows 10 1809+ / 11 x64 | Instalador y paquete portable; edición completa, exportación, importación y actualización automática |
| macOS 12+ (Apple Silicon) | Paquetes `.dmg` y `.tar.gz` (bundle `.app` con icono icns); edición, exportación e importación completas; sin actualización automática |
| Linux x86_64 (Ubuntu 20.04+) | Paquetes `.deb` y `.tar.gz` (entrada de escritorio e iconos); edición, exportación e importación completas; sin actualización automática |

## Calidad y verificación

- Suite de pruebas: `yamd_tests` local **533 casos / 44,012 comprobaciones, todas correctas** (las cifras cambian durante el desarrollo).
- Análisis: CommonMark 0.31.2 **652/652**; pruebas de grupos de grafemas UAX #29; 10 millones de iteraciones de fuzzing de texto y 1 millón de fuzzing del modelo de edición; inmersión ASan de 24 h (86.503,7 s acumulados / 163,15 millones de operaciones, sin aserciones fallidas ni informes del sanitizador).
- Rendimiento: umbrales numéricos para arranque en caliente, primer fotograma, edición/apertura/guardado de documentos grandes, exportación y desplazamiento; herramientas y líneas base en `tools/bench/` y `tests/data/`.
- CI: compilación y pruebas en Windows MSVC, Linux GCC/Clang y macOS Clang, además de compilaciones con sanitizadores y umbrales de rendimiento; el flujo de publicación compila, verifica y sube los paquetes de escritorio de las tres plataformas a GitHub Releases.

Son registros actuales del espacio de trabajo; consulta [docs/05-nfr.md](docs/05-nfr.md) y `docs/verification/` para los criterios de 1.0 y las evidencias.

## Principios de diseño

1. **Los archivos son los datos.** Los documentos siguen siendo texto plano en disco; sin base de datos privada ni cambios que el usuario no pidió.
2. **El código fuente es la única verdad.** Diseño, cursor y selección se derivan de los desplazamientos del código; cada acción es una transacción de código reversible; guardar no pierde formato.
3. **Nunca perder ni dañar archivos del usuario.** Seguridad de datos > funciones > rendimiento > apariencia.
4. **Nunca hacer esperar.** Abrir, escribir, desplazarse y buscar no se atascan al crecer el documento; el trabajo inacabado se divide al fondo.
5. **No cargar al sistema.** Sin proceso en segundo plano ni cambios de ajustes del sistema; solo E/S local necesaria y acciones de red explícitas.
6. **Medido es terminado.** Cada función tiene pruebas de aceptación; cada requisito no funcional, un umbral numérico.

## Arquitectura

```text
Capa UI            shell · editor · render · ui_cui        (única capa que llama a CUI)
   ↓
Capa núcleo        cmd · model · md · text · layout · font  (probable sin ventana)
   ↓
Capa servicios     file · workspace · io · search · config
   ↓
Capa plataforma    Win32 · Cocoa · X11 · fuentes · portapapeles
```

| Diseño | Enfoque | Por qué importa |
|---|---|---|
| Código fuente como única verdad | El modelo del documento solo guarda el código; diseño, cursor y selección derivan de sus desplazamientos | Sin pérdida de formato al guardar; deshacer es una transacción de código; interoperable con archivos de Typora |
| Tabla de piezas + índice de líneas ordenado | Texto original e insertado en piezas; índice de líneas reconstruido perezosamente tras editar | Editar no mueve todo el documento; búsqueda de línea logarítmica en archivos grandes |
| Composición por ventana visible | Solo se analizan, componen y dibujan los bloques cercanos a la vista; el resto usa alturas estimadas | El coste por fotograma se desacopla de la longitud del documento |
| Análisis y resaltado incrementales | Se reanalizan solo los bloques modificados por rango; el resaltado de código es incremental por bloque y por fragmentos en segundo plano | La latencia de entrada no crece con el tamaño del documento |
| C99 + CUI | CUI para ventanas, menús y pestañas; composición, editor y analizador propios | Sin Chromium/Node; ruta de arranque y superficie de fallos controladas |
| Guardado atómico | Archivo temporal en el mismo directorio → volcar → reemplazo atómico; instantánea de recuperación periódica | Una interrupción nunca corrompe el original |
| Arquitectura testeable | El núcleo no llama a CUI; las pruebas inyectan entrada, releen el dibujo y capturan ventanas ocultas | Pruebas de especificación, fuzzing y umbrales de CI automáticos |

Los componentes de terceros están fijados en `third_party/`; versiones, licencias y objetivos de compilación en [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Hoja de ruta

| Hito | Estado |
|---|---|
| M0 base · M1 núcleo de texto · M2 análisis Markdown | Terminado (M1 funciones y verificación terminadas, aceptación final pendiente) |
| M3 composición y render · M4 WYSIWYG · M5 archivos y espacio de trabajo · M6 tablas/código/imágenes/preferencias | Parte principal terminada: composición de texto y render de imágenes, máquina de estados de edición, ruta de comandos e IME, bucles de archivos/espacio de trabajo, tablas/resaltado de código/interacciones de imagen, nueve secciones de preferencias e i18n |
| M7 fórmulas y diagramas · M8 eficiencia de edición | Núcleo M7, edición de código con vista previa en vivo, avisos de error, snapshots (300/60), 100 millones de fuzzing y aprobación visual humana completados. M8 emparejamiento automático y puntuación inteligente terminados |
| M9 importación/exportación · M10 personalización | Nueve formatos de exportación (incluidas imágenes), diez formatos de importación integrados, exportación por comando externo, atajos personalizados, idiomas de interfaz y paquetes de idioma terminados; revisión manual M9 con software de referencia en curso |
| M11 endurecimiento y publicación | Instalador/portable de Windows, `.app`/`.dmg` de macOS, `.deb`/`.tar.gz` de Linux, icono de la aplicación/diálogo Acerca de y actualización automática de Windows terminados; actualización automática de Linux/macOS y resto de endurecimiento pendientes |

## Compilar y ejecutar

### Dependencias

- CMake 3.20 o superior
- Compilador C99: MSVC 2022, GCC o Clang
- Rust 1.89+ y Cargo: compila la ABI C estática de resvg (`third_party/resvg-capi`)
- Linux: iconv (incluido en glibc)
- No se necesita NASM/Meson/pkg-config: dav1d se compila desde fuentes C y libjpeg-turbo desactiva SIMD y usa su compilación ExternalProject
- Las pruebas necesitan una fuente china del sistema: Microsoft YaHei en Windows, PingFang en macOS; en Linux mínimo, instala `fonts-wqy-microhei` o `fonts-noto-cjk`
- CUI y todos los decodificadores de imágenes están fijados en `third_party/`; no hace falta instalarlos aparte ni conexión de red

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

### Ejecutar

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Con Ninja en Windows el binario está en `build\bin\yamd.exe`; con generadores multi-configuración (como Visual Studio), en `build\bin\RelWithDebInfo\yamd.exe`.

En máquinas ruidosas, `YAMD_TEST_TIMING=0` mantiene la salida de tiempos de fotograma sin veredictos de P99/fotogramas perdidos; `-DYAMD_BENCH_GATE=OFF` desactiva los umbrales de rendimiento; `-DYAMD_SANITIZE=ON` activa compilaciones con sanitizadores.

## Rutas de configuración

- Configuración: `%APPDATA%\YaMD\config.jsonc` (en Linux/macOS, `$XDG_CONFIG_HOME/yamd/config.jsonc` o `~/.config/yamd/config.jsonc`; `YAMD_CONFIG` lo sobrescribe)
- Paquetes de idioma: `<carpeta de configuración>/lang/<id>.json`
- Temas: `<carpeta de configuración>/themes/`
- Caché de imágenes: por defecto `<carpeta de configuración>/cache/images/`, modificable en Preferencias o con `image_cache_dir`
- Instaladores de actualización descargados: `<carpeta de configuración>/updates/`

## Estructura del proyecto

```text
src/
  core/       núcleo de texto, modelo de documento, analizador Markdown, tabla de comandos, composición, fuentes, fórmulas y diagramas
  service/    E/S de archivos, ajustes, temas, resaltado de sintaxis, decodificación/caché de imágenes, importación/exportación, actualizador y SHA-256
  shell/      UI: carcasa de ventana, editor de lienzo, diálogo de actualización, preferencias
  app/        ciclo de vida, pestañas, espacio de trabajo y tareas en segundo plano
  support/    grupos de memoria, reloj, registro, rutas y ayudantes de plataforma
tests/        pruebas unitarias, de integración, de especificación, de interacción y fixtures
  data/       CommonMark 0.31.2, UAX #29, líneas base de rendimiento
tools/        benchmarks, conjuntos de datos, fuzzing, empaquetado de release (NSIS) y pruebas de mutación
third_party/  CUI 1.6.0 y decodificadores de imágenes (versiones fijas)
docs/         producto, matriz de funciones, interacción, arquitectura, NFR, TDD, riesgos e informes de verificación
```

## Documentación

| Documento | Contenido |
|---|---|
| [01 Alcance del producto](docs/01-product-scope.md) | Público, alcance, no objetivos y diferencias documentadas con Typora |
| [02 Matriz de funciones](docs/02-feature-matrix.md) | Comparación detallada de 159 funciones, prioridades e hitos |
| [03 Interacción y diseño](docs/03-interaction-layout.md) | Estructura de ventana, estados de visualización, menús y atajos |
| [04 Arquitectura y modelo de datos](docs/04-architecture.md) | Capas, modelo de datos, hilos, carencias de CUI, temas y extensiones |
| [05 Requisitos no funcionales](docs/05-nfr.md) | Umbrales numéricos de arranque, latencia, memoria, estabilidad y seguridad |
| [06 Plan TDD](docs/06-tdd-plan.md) | Secuencias rojo-verde-refactor y criterios de aceptación por hito |
| [07 Riesgos y prioridades](docs/07-risks-and-priorities.md) | Reglas de prioridad, orden de recorte, riesgos y respuestas |
| [Informes de verificación](docs/verification/) | Avance M0–M7, cobertura, rendimiento y actas de aceptación |

Los IDs de función son `FR-área-nn`, los no funcionales `NFR-área-nn`, los casos de prueba `TC-área-nn`, los hitos M0–M11. Consulta [06 §6.3](docs/06-tdd-plan.md) para numeración y niveles de prueba.

## Contribuir

El proyecto es joven y las interfaces y la documentación cambian rápido. Antes de enviar cambios, lee [04 §4.1](docs/04-architecture.md) y [06 §6.2](docs/06-tdd-plan.md), y asegúrate de que:

- `ctest` pasa en local;
- cada corrección de error incluye una prueba que falla primero y pasa después;
- la capa núcleo no llama a CUI; las nuevas llamadas de UI a CUI viven en la capa adaptadora `ui_cui`.

## Licencia

YaMD se distribuye bajo la [licencia MIT](LICENSE), Copyright (c) 2026 YaMD contributors. Puedes usarlo, modificarlo y redistribuirlo libremente, incluso comercialmente, siempre que las copias conserven el aviso de copyright y de licencia. `third_party/cui/` es CUI 1.6.0 (commit fijo `29d34e4`), también bajo licencia MIT; el origen, las versiones y las licencias de los demás componentes de terceros están en [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Referencias

- [CUI](https://github.com/yappologistic/CUI): ventanas, controles, lienzo dibujado a medida e interfaces de prueba
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/): referencias de aceptación del análisis Markdown
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0: segmentación de grupos de grafemas
- [Documentación de Typora](https://support.typora.io/): referencia funcional
