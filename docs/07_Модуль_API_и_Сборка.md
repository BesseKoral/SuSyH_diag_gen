# 07. Модуль `API`, Сериализация и Система сборки

← [06_Модуль_Processor](06_%D0%9C%D0%BE%D0%B4%D1%83%D0%BB%D1%8C_Processor.md) | [Общая архитектура](%D0%9E%D0%B1%D1%89%D0%B0%D1%8F%20%D0%B0%D1%80%D1%85%D0%B8%D1%82%D0%B5%D0%BA%D1%82%D1%83%D1%80%D0%B0.md) | Далее: [08_Аудит_проблем_и_План_рефакторинга](08_%D0%90%D1%83%D0%B4%D0%B8%D1%82_%D0%BF%D1%80%D0%BE%D0%B1%D0%BB%D0%B5%D0%BC_%D0%B8_%D0%9F%D0%BB%D0%B0%D0%BD_%D1%80%D0%B5%D1%84%D0%B0%D0%BA%D1%82%D0%BE%D1%80%D0%B8%D0%BD%D0%B3%D0%B0.md) →

Этот документ описывает внешний контур библиотеки: состояние публичного C++ интерфейса (`include/diagram_generator/`, `src/api/`), требования к сериализации выходных данных, а также аудит `CMakeLists.txt` и тестовой инфраструктуры.

---

## 1. Текущее состояние публичного API

В структуре репозитория заложены три файла публичного слоя:
- `include/diagram_generator/models.h` — **0 байт (пуст)**;
- `include/diagram_generator/generator.h` — **0 байт (пуст)**;
- `src/api/generator.cpp` — **0 байт (пуст)**.

На данный момент точка входа фактически сэмулирована вручную внутри `tests/test_main.cpp`, который напрямую подключает внутренние заголовки `theory_parser.h`, `qgraf_runner.h`, `qgraf_parser.h`, `manipulator.h` и `entities.h`.

### Что должен предоставлять чистый внешний интерфейс `dg`

Поскольку библиотека создается как независимый API-модуль для другой программы, внешний пользователь **не должен** знать про `QgrafVoidDiagram`, временные файлы `model.mod` или вручную вызывать `TheoryParser` $\to$ `QgrafRunner` $\to$ `QgrafParser` $\to$ `Manipulator`.

Рекомендуемый дизайн фасада в `include/diagram_generator/`:

```mermaid
flowchart LR
    Host["Хост-программа"] -->|"строка/путь теории + настройки QGRAF"| Gen["dg::DiagramGenerator (Facade)"]
    Gen --> TP["io::TheoryParser"]
    Gen --> QR["adapter::QgrafRunner"]
    Gen --> QP["io::QgrafParser"]
    Gen --> MP["processor::Manipulator"]
    Gen --> SER["io::Serializer"]
    SER -->|"Готовые строки выражений + метаданные Theory"| Host
```

1. **`include/diagram_generator/models.h` + публичные заголовки модели данных (`entities.h`, `dictionaries.h`, `serializer.h`)**:
   - чистая модель данных AST (`dg::core::Theory`, `Propagator`, `Expression`, `Component` и его 9 подклассов с методами экспорта `get_momentum_factors()`, `ComplexConstant::get_numerator()` и др.) выносится в публичные заголовки `include/diagram_generator/`, не имеющие ни одной зависимости от QGRAF, файловых адаптеров или внутреннего `Manipulator`;
   - конфигурация генератора (`dg::GeneratorConfig`: путь к бинарнику QGRAF или автопоиск, рабочая папка, топологические опции QGRAF вроде `onepi`/`notadpole`, флаг очистки временных файлов, настройки `SerializeOptions`);
   - структура результата генерации `dg::GenerationResult`:
     - объект `dg::core::Theory` со всеми транзитными данными для хост-программы (`type`, сырые строки `raw_filter_s`/`raw_filter_h`, `options`, `loops`, `order`, `propagators`);
     - список сгенерированных диаграмм (имя топологии QGRAF `d1..dN`, топологический `symmetry_factor`, список аналитических слагаемых **одновременно** и в виде C++ AST `std::vector<core::Expression>`, и в виде готовых сериализованных строк `std::vector<std::string>`);
     - статистика (число топологий QGRAF, общее число слагаемых, время генерации).
2. **`include/diagram_generator/generator.h` + `src/api/generator.cpp`**:
   - методы высокого уровня:
     - `generate_from_string(std::string_view theory_text)` $\to$ `GenerationResult`;
     - `generate_from_file(const std::filesystem::path& theory_file)` $\to$ `GenerationResult`;
     - вспомогательный метод полной сериализации в выходной текстовый поток/строку для бесшовной передачи в парсер хост-программы.
   - единая иерархия исключений (например, `dg::ParseError`, `dg::QgrafExecutionError`, `dg::ValidationError`, наследуемые от `std::runtime_error`), гарантирующая отсутствие `std::abort()` внутри библиотеки.

---

## 2. Требования к Сериализатору (`AST -> String`)

Сейчас сериализация написана как временная функция `component_to_string` в `tests/test_main.cpp:13-68`. При переносе ее в полноценный модуль (например, `src/io/serializer.h/.cpp`) необходимо закрыть следующие расхождения с форматом хост-программы:

| Узел AST | Как печатает временный код в `test_main.cpp` | Как ДОЛЖЕН печатать боевой сериализатор |
| :--- | :--- | :--- |
| **`Field` / источники** | `[-2]F#_1^2{1}`, `[1]J_1^1{-3}`, `[1]Jc#|_2^6{30}`, `F_1^9{-1}` | **Без `[qgraf_id]`** в боевом режиме (оставить `[id]` только под флагом `debug_print_qgraf_ids = false`); источник духов — **`jc`**, порядок сопряжений — **`|#`** (`jc|#_2^6{30}`); сохранение `_` vs `^` у калибровочного индекса (`F_1_9{1}`) |
| **`Operator`** | `D_1{_1}{^2}(...)` (две отдельные пары фигурных скобок при наличии обоих индексов) | `D_1{_1^2}(...)` (оба спинорных индекса внутри одной пары `{...}`, чтобы строка валидно читалась обратно `ExpressionParser`-ом!) |
| **`ReservedConstant`** | `K2{6}` (степень потеряна) | `K2^-1{1}`, `K2{6}`, `K1` (печать `^power`, если `power != 1`) |
| **`Momentum`** | `[UNPRINTABLE_COMPONENT]` | `I{1^-2}` (печать импульса и `^power` внутри `{...}` при `power != 1`) |
| **`DeltaFunction`** | `[UNPRINTABLE_COMPONENT]` | `d_{1}{12}` |
| **`ComplexConstant`** | `[UNPRINTABLE_COMPONENT]` | `<...>`, `<...>/<...>` (обход потока `MathToken`) |
| **`Constant`** | `e^4*i` (алфавитный порядок из `std::map`) | `Serializer` печатает компоненты строго в порядке их следования в `Expression` (сохраняя `e^0` в пропагаторах), а канонический порядок `i*e^4` формирует `Manipulator::finalize_expression` |
| **`NumericConstant`** | `4/3`, `-1/8`, `1` | Всегда явная дробь `num/den` или целое `num` (`1*...`, `-1*...`), так как в грамматике `FOCGMD` унарный минус без числа (`-i*...`) синтаксически невалиден |

> [!TIP]
> **Золотой инвариант Round-Trip тестирования**
> Для любого выражения из входного файла теории (`Type`, `FilterS`/`FilterH`, `Propagators`, `Vertexes`) должно выполняться свойство **Round-Trip**:
> $$\text{ parse}(\text{serialize}(\text{parse}(S))) \equiv \text{parse}(S).$$
> Наличие полноценного сериализатора сразу позволит написать автоматические unit-тесты на парсер и `Core`!

---

## 3. Аудит системы сборки CMake (`CMakeLists.txt`)

### 3.1. Как устроена сборка сейчас
- Корневой `CMakeLists.txt`: задает C++17 (`CMAKE_CXX_STANDARD 17`, `CMAKE_CXX_STANDARD_REQUIRED ON`), экспортирует `compile_commands.json`, подключает `src` и `tests`.
- `src/CMakeLists.txt`:
  - собирает статическую библиотеку `dg_core` со строгими флагами предупреждений (`-Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion -Wsign-conversion -Wnull-dereference -Wformat=2`);
  - выставляет `target_include_directories(dg_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})`, делая все внутренние папки `src/` публичными.
- `tests/CMakeLists.txt`:
  - создает исполняемый файл `run_tests`, перечисляя в `add_executable` **все `.cpp` файлы из `src/` повторно**, и одновременно линкует `target_link_libraries(run_tests PRIVATE dg_core)`!

### 3.2. Проблемы в CMake и тестах

1. **Двойная компиляция всех исходников в `tests/CMakeLists.txt`**:
   Поскольку `run_tests` включает все `src/*/*.cpp` напрямую в свои `SOURCES`, каждый файл библиотеки компилируется дважды (один раз для `libdg_core.a` со строгими флагами `-Werror -Wconversion`, второй раз для `run_tests` с ослабленными флагами), а линкер берет объектные файлы напрямую из `run_tests`, игнорируя `libdg_core.a`! Достаточно оставить в `add_executable(run_tests test_main.cpp)` только файлы самих тестов и линковать `dg_core`.
2. **Утечка внутренних заголовков вместо `include/`**:
   `dg_core` экспортирует `PUBLIC` директорию `src/`, а папка `include/` вообще не подключена к `target_include_directories`! Правильная схема для библиотеки:
   - `PUBLIC` — `${CMAKE_SOURCE_DIR}/include` (только публичный API `diagram_generator/...`);
   - `PRIVATE` (или `PUBLIC` только для внутренней таргет-библиотеки при тестировании white-box unit-тестами) — `${CMAKE_CURRENT_SOURCE_DIR}` (`src/`).
3. **Непереносимые хардкод-пути в `tests/test_main.cpp:82-84`**:
   ```cpp
   std::filesystem::path qgraf_bin_dir = "/home/korkal/programming/Science/qgraf-3.6.10/";
   std::filesystem::path qgraf_files_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/debug_qgraf_files/";
   std::filesystem::path progon_dir = "/home/korkal/programming/Science/diag_gen_ref/tests/Test_progon/";
   ```
   При запуске на другой машине или из другой папки тест упадет. Путь к QGRAF должен определяться каскадно (`DG_QGRAF_EXECUTABLE` $\to$ поиск `qgraf` в системном `PATH` $\to$ CMake-опция, без необходимости хранить внешний `form.sty`), а пути к тестовым данным — относительно `CMAKE_CURRENT_SOURCE_DIR` / `PROJECT_SOURCE_DIR`. Поскольку лицензия QGRAF запрещает редистрибуцию бинарника и исходников QGRAF в нашем репозитории и публичном CI, модульные и 2-петлевые регрессионные тесты `Manipulator` должны работать автономно на фикстуре `output.txt`, а интеграционный тест `QgrafRunner` — пропускаться (`SKIPPED`), если `qgraf` локально не установлен (подробная схема поставки и `scripts/setup_qgraf.sh` описана в [09_Лицензия_версии_и_поставка_Qgraf](09_%D0%9B%D0%B8%D1%86%D0%B5%D0%BD%D0%B7%D0%B8%D1%8F_%D0%B2%D0%B5%D1%80%D1%81%D0%B8%D0%B8_%D0%B8_%D0%BF%D0%BE%D1%81%D1%82%D0%B0%D0%B2%D0%BA%D0%B0_Qgraf.md)).
4. **Отсутствие автоматических проверок (assertions) в `ctest`**:
   `add_test(NAME SimpleCoreTests COMMAND run_tests)` считает тест пройденным, просто если программа не выбросила исключение (`return 0`), даже когда она сгенерировала 78 неверных слагаемых вместо 306 эталонных! При этом в репозитории **уже лежит идеальный эталон** `tests/Test_progon/2 петли SQCD (1).txt`, по которому можно автоматически сверять количество слагаемых, коэффициенты и структуру каждой диаграммы.
5. **Пустая единица трансляции `src/api/generator.cpp` (0 байт) под `-Wpedantic -Werror`**:
   Файл включен в `DG_SOURCES` в `src/CMakeLists.txt`. Стандарт ISO C++ запрещает полностью пустые единицы трансляции, поэтому на строгих компиляторах сочетание `-Wpedantic -Werror` вызовет ошибку сборки до реализации фасада API (или добавления минимального символа/заглушки).

---

## 4. Чеклист по модулю `API`, сериализации и сборке

- [x] Базовый каркас CMake со строгими флагами компилятора на `dg_core`
- [x] Интеграционный стенд `test_main.cpp` и эталонный файл `2 петли SQCD (1).txt`
- [x] Реализовать `dg::io::Serializer` для всех 9 типов `Component` (с Round-Trip тестами)
- [x] Спроектировать и заполнить `include/diagram_generator/models.h`, `include/diagram_generator/generator.h` и `src/api/generator.cpp`
- [x] Убрать повторную компиляцию `src/**/*.cpp` из `tests/CMakeLists.txt` и настроить `target_include_directories` на `include/`
- [x] Убрать захардкоженные пути `/home/korkal/...` из тестов и удалить из репозитория копию авторского `tests/debug_qgraf_files/form.sty`
- [x] Написать автономные модульные и регрессионные тесты без вызова внешнего бинарника QGRAF (на готовом `tests/debug_qgraf_files/output.txt` со сверкой против эталона `2 петли SQCD (1).txt`), а живой тест `QgrafRunner` запускать условно при наличии локального `qgraf`
- [x] Добавить `scripts/setup_qgraf.sh` для локальной установки/компиляции `stable`-версии QGRAF пользователем и оформить лицензионное уведомление в `LICENSE` / `README.md` (см. [09_Лицензия_версии_и_поставка_Qgraf](09_%D0%9B%D0%B8%D1%86%D0%B5%D0%BD%D0%B7%D0%B8%D1%8F_%D0%B2%D0%B5%D1%80%D1%81%D0%B8%D0%B8_%D0%B8_%D0%BF%D0%BE%D1%81%D1%82%D0%B0%D0%B2%D0%BA%D0%B0_Qgraf.md))
