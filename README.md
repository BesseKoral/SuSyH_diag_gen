# DiagramGenerator

**`DiagramGenerator`** (`dg`) — автономная библиотека на **C++17**, адаптирующая топологический генератор диаграмм Фейнмана **QGRAF** к аналитической генерации **суперграфов** (диаграмм Фейнмана в суперпространстве для суперсимметричных калибровочных теорий, таких как $\mathcal{N}=1$ SQCD и SYM).

Библиотека спроектирована как встраиваемый C++ API-модуль для внешней программы символьных вычислений в суперполевом формализме: она принимает описание лагранжиана теории в грамматике `FOCGMD`, сводит вершины и пропагаторы к топологической модели QGRAF, выполняет потокобезопасный запуск внешнего процесса QGRAF и аналитически «одевает» полученные топологии с точным расчетом симметрийных весов, переиндексацией немых точек/цветовых/спинорных индексов и строгим учетом знаков антикоммутации Грассмана.

---

## Архитектура и границы ответственности

```text
include/diagram_generator/   Публичный C++17 API (фасад, модели данных AST и сериализатор)
  ├── generator.h            Класс dg::DiagramGenerator (generate_from_string / generate_from_file)
  ├── models.h               Конфигурация, GenerationResult и иерархия исключений dg::Error
  ├── entities.h             Полиморфное дерево выражений AST (Theory, Expression, 9 типов Component)
  ├── dictionaries.h         Физические словари суперполей, источников, операторов и генераторов
  └── serializer.h           Беспотерьная сериализация AST обратно в синтаксис хост-программы
src/                         Изолированные внутренние движки (PRIVATE в CMake)
  ├── core/                  Реализация AST, грассмановой четности и 64-битной рациональной арифметики
  ├── io/                    Lexer, TheoryParser, ExpressionParser, QgrafParser, Serializer
  ├── adapter/               Потокобезопасный QgrafRunner (fork/execvp, встроенный dg_style.sty)
  ├── processor/             Аналитическое ядро Manipulator (PairingSignature, |S_qgraf| * mult)
  └── api/                   Реализация публичного фасада DiagramGenerator
scripts/setup_qgraf.sh       Пользовательский скрипт локальной сборки внешнего QGRAF
docs/                        Параллельная архитектурная и математическая документация (Obsidian Wiki)
tests/                       Модульные и интеграционные автотесты GoogleTest (50+ тестов)
```

### За что отвечает `DiagramGenerator`:
- строгий разбор входного описания теории (`Type:`, транзитные `FilterS:` / `FilterH:`, `Option:`, `Loops:`, `Order:`, `Propagators:`, `Vertexes:`) в полиморфное AST `dg::core::Theory`;
- топологическая редукция суперполевых вершин и пропагаторов, предпусковая проверка ограничений QGRAF (`3 <= degree <= 8`, отсутствие смешивания пропагаторов, грассманова четность, лимит 80 символов на строку) и потокобезопасный запуск QGRAF без мутации `cwd` родительского процесса;
- подстановка аналитических вершин, фильтрация по порядку константы связи `Order:`, бесколлизионный накопительный сдвиг немых точек вершин, калибровочных и спинорных индексов (`{^a}` / `{_a}`);
- точная комбинаторика спариваний Вика через каноническую сигнатуру ребер `PairingSignature` с весом $|S_{\text{qgraf}}| \times \text{multiplicity}$ и строгим подсчетом знаков перестановки антикоммутирующих полей и ковариантных производных $D_\alpha, \bar{D}_{\dot{\alpha}}$;
- конвертация внутренних линий в производные по источникам (`F -> j`, `V -> J`, `C -> jc` с каноническим порядком сопряжений `|#`) и выдача результата через двойной контракт C++ API.

### За что отвечает внешняя хост-программа:
- расстановка петлевых импульсов по внутренним линиям, вариационная подстановка аналитических пропагаторов из `result.theory.propagators`, вычисление $D$-алгебры, свертка цветовых факторов ($T^a{}_b{}^c$, $f^{abc}$) и применение фильтров `FilterS` / `FilterH`.

---

## Двойной контракт публичного C++ API

Внешняя C++ программа линкует таргет `DiagramGenerator::diagram_generator` (экспортирующий только `include/`, без утечки внутренних заголовков `src/`) и может работать с результатом как в **строковом**, так и в **прямом объектном (AST)** режиме без повторного парсинга текста:

```cpp
#include <diagram_generator/generator.h>
#include <iostream>

int main() {
    dg::GeneratorConfig cfg;
    // Если qgraf_executable не задан явно, выполняется каскадный поиск:
    // DG_QGRAF_EXECUTABLE -> DG_QGRAF_DIR -> системный PATH.
    cfg.qgraf_options = {"onepi"};

    const dg::DiagramGenerator generator(cfg);
    const dg::GenerationResult result = generator.generate_from_file("sqcd_2loop.txt");

    // Режим 1: готовый поток сериализованных слагаемых и транзитный заголовок теории
    std::cout << "Всего слагаемых: " << result.total_terms << "\n";
    const std::string all_terms_text = result.to_terms_string();

    // Режим 2: прямой обход живого AST в памяти (Theory, Propagator, Expression, Component)
    for (const auto& prop : result.theory.propagators) {
        // Доступ к prop.fields и prop.analytical_part (get_momentum_factors() и др.)
        (void)prop;
    }
    for (const auto& diag : result.diagrams) {
        for (const auto& expr : diag.terms) {
            (void)expr;
        }
    }
}
```

Все ошибки транслируются в типизированные исключения без вызовов `std::abort()`:
- `dg::Error` (`: std::runtime_error`) — базовое исключение библиотеки;
- `dg::ParseError` — ошибки синтаксиса входной теории или чтения файла;
- `dg::ValidationError` — нарушение физических или топологических инвариантов модели;
- `dg::QgrafError` — отсутствие бинарника QGRAF, неподдерживаемая дефектная версия или ошибка выполнения процесса QGRAF.

---

## Установка внешней зависимости QGRAF

В соответствии с лицензией автора QGRAF репозиторий `DiagramGenerator` **не содержит** исходного кода, стилевых файлов или бинарников QGRAF. Поддерживаются актуальная стабильная ветка **QGRAF `3.6.4+`** (`stable`) и совместимые сборки **`4.0.5+`** (известные дефектные релизы `3.6.0–3.6.3` и `4.0.0–4.0.4` автоматически отклоняются).

1. **Автоматизированная локальная сборка (требуется `gfortran`)**:
   ```bash
   ./scripts/setup_qgraf.sh
   ```
   Либо офлайн-сборка из архива/исходника, самостоятельно скачанного с официального сайта QGRAF (http://cefema-gt.tecnico.ulisboa.pt/~paulo/qgraf.html):
   ```bash
   ./scripts/setup_qgraf.sh --from-source /path/to/qgraf-3.6.x.tgz --prefix ~/.local/bin
   ```
2. **Подключение уже установленного бинарника**:
   Добавьте директорию с `qgraf` в системный `PATH`, либо укажите путь через переменную окружения `DG_QGRAF_EXECUTABLE` (или `DG_QGRAF_DIR`), либо передайте `GeneratorConfig::qgraf_executable` в C++ коде.

---

## Сборка и верификация

Требования: CMake $\ge 3.16$, компилятор с поддержкой C++17 (GCC $\ge 10$ или Clang $\ge 12$), GoogleTest (находится в системе автоматически либо подтягивается через `FetchContent`).

```bash
# Сборка с санитайзерами AddressSanitizer + UndefinedBehaviorSanitizer и -Werror
cmake -S . -B build/gcc-asan -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DDG_ENABLE_SANITIZERS=ON \
  -DDG_WARNINGS_AS_ERRORS=ON
cmake --build build/gcc-asan -j

# Запуск полного набора модульных, black-box API и математических тестов
ctest --test-dir build/gcc-asan --output-on-failure
```

- **Математическая верификация**: интеграционный тест [test_sqcd_2loop.cpp](file:///home/korkal/programming/Science/diag_gen_ref/tests/integration/test_sqcd_2loop.cpp) проверяет Round-Trip сериализации, парность всех калибровочных и спинорных индексов и **точную знаковую алгебраическую биекцию** всех 31 двухпетлевых топологий $\mathcal{N}=1$ SQCD (`309` сгенерированных слагаемых $\leftrightarrow$ `306` слагаемых эталона, строгое равенство всех `234 == 234` канонических мономов и контрольной суммы $\sum |c| = \frac{158\,795}{32\,768}$).
- **Автономный режим для CI (без установленного QGRAF)**: при отсутствии QGRAF (или `DG_QGRAF_EXECUTABLE=/nonexistent`) все офлайн модульные и 2-петлевые математические тесты выполняются на сохраненной фикстуре `tests/debug_qgraf_files/output.txt`, а живые тесты запуска процесса QGRAF корректно помечаются как `Skipped`.

---

## Уведомление о внешней зависимости QGRAF и академическое цитирование

- Собственный исходный код `DiagramGenerator` является независимой разработкой на C++17, не включает в себя и не линкует код QGRAF.
- Внешняя программа **QGRAF** (*Copyright © 1990–2026 by Paulo Nogueira*, http://cefema-gt.tecnico.ulisboa.pt/~paulo/qgraf.html) является проприетарным бесплатным программным обеспечением (*gratis*, не Open Source). Согласно условиям ее лицензии:
  1. Загрузка и использование QGRAF разрешены **исключительно для фундаментальных академических исследований и образовательных целей** (*Academic Research and Teaching / Education activities in basic scientific fields*). Коммерческое использование запрещено.
  2. Редистрибуция исходных кодов, стилевых файлов или исполняемых файлов QGRAF без письменного разрешения автора запрещена.
  3. В любых научных работах и публикациях, использующих результаты генерации диаграмм с применением QGRAF, **обязательна** ссылка на оригинальную статью:
     > P. Nogueira, *"Automatic Feynman graph generation"*, J. Comput. Phys. **105** (1993) 279–289.
