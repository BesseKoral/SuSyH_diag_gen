# 03. Модуль `Core` (`dictionaries` и `entities`)

← [02_Математика_и_алгоритм_суперграфов](02_%D0%9C%D0%B0%D1%82%D0%B5%D0%BC%D0%B0%D1%82%D0%B8%D0%BA%D0%B0_%D0%B8_%D0%B0%D0%BB%D0%B3%D0%BE%D1%80%D0%B8%D1%82%D0%BC_%D1%81%D1%83%D0%BF%D0%B5%D1%80%D0%B3%D1%80%D0%B0%D1%84%D0%BE%D0%B2.md) | [Общая архитектура](%D0%9E%D0%B1%D1%89%D0%B0%D1%8F%20%D0%B0%D1%80%D1%85%D0%B8%D1%82%D0%B5%D0%BA%D1%82%D1%83%D1%80%D0%B0.md) | Далее: [04_Модуль_IO](04_%D0%9C%D0%BE%D0%B4%D1%83%D0%BB%D1%8C_IO.md) →

Модуль `Core` (`src/core/`) образует фундамент библиотеки и не зависит ни от каких других модулей проекта. Он состоит из двух подсистем:
- **`dg::core::dict`** (`dictionaries.h`, `dictionaries.cpp`) — статические таблицы физических и синтаксических признаков символов теории;
- **`dg::core`** (`entities.h`, `entities.cpp`) — полиморфное AST-дерево математических выражений и высокоуровневые структуры данных теории (`Propagator`, `Vertex`, `Theory`).

---

## 1. Зона ответственности

**За что `Core` отвечает:**
- Классификация идентификаторов теории (`F, V, C, j, J, jc`, `D`, `y, T, f`, `i, e`, `K`, `I`, `d`) и их физических атрибутов (грассманова нечетность, признак источника, маппинг «поле $\to$ источник»).
- Представление любого выражения теории в памяти в виде строго типизированного дерева объектов с глубоким копированием (value semantics поверх полиморфных `std::unique_ptr<Component>`).
- Структурное (`is_structurally_equal`) и топологическое (`is_topologically_equal`) сравнение узлов и выражений.
- Извлечение «голых» полей сквозь обертки операторов `D(...)` (`extract_bare_fields`, `get_all_fields_mut`).
- Массовый сдвиг индексов (`shift_indices`) и точная арифметика рациональных дробей (`NumericConstant`).

**За что `Core` НЕ отвечает:**
- Парсинг строк и форматирование AST обратно в текст (задача [04_Модуль_IO](04_%D0%9C%D0%BE%D0%B4%D1%83%D0%BB%D1%8C_IO.md)).
- Знание о синтаксисе файлов QGRAF (`_conj`, `_bar`, `*vx`) (задача [05_Модуль_Adapter_Qgraf](05_%D0%9C%D0%BE%D0%B4%D1%83%D0%BB%D1%8C_Adapter_Qgraf.md) и `QgrafParser`).
- Комбинаторика диаграмм, перестановки и слияние вершин (задача [06_Модуль_Processor](06_%D0%9C%D0%BE%D0%B4%D1%83%D0%BB%D1%8C_Processor.md)).

---

## 2. Архитектура классов AST

```mermaid
classDiagram
    class Component {
        <<abstract>>
        +get_type() ComponentType
        +clone() unique_ptr~Component~
        +is_grassmann_odd() bool
        +is_structurally_equal(other) bool
        +is_topologically_equal(other) bool
        +shift_indices(point_shift, gauge_shift) void
        +get_max_gauge_index() int
    }

    class Expression {
        -vector~unique_ptr~Component~~ components_
        +add_component(comp) void
        +extract_bare_fields() Expression
        +clone_without_operators() Expression
        +get_all_fields_mut() vector~Field*~
        +is_structurally_equal(other) bool
        +is_topologically_equal(other) bool
        +shift_indices(point_shift, gauge_shift) void
    }

    class Field {
        -string letter_
        -int number_
        -vector~char~ conjugations_
        -unsigned int point_
        -unsigned int gauge_index_
        -int momentum_val_
        -vector~int~ momentum_factors_
        -bool is_source_
        -bool is_grassmann_odd_
        -optional~int~ qgraf_id_
        +convert_to_source() void
    }

    class Operator {
        -string letter_
        -vector~char~ conjugations_
        -unsigned int point_
        -optional~int~ spinor_index_down_
        -optional~int~ spinor_index_up_
        -unique_ptr~Component~ argument_
    }

    class Generator {
        -char letter_
        -vector~char~ conjugations_
        -vector~GeneratorIndex~ indices_
    }

    class Constant {
        -char letter_
        -int power_
    }

    class ReservedConstant {
        -char letter_
        -unsigned int number_
        -int momentum_val_
    }

    class Momentum {
        -char letter_
        -int momentum_val_
        -int power_
    }

    class DeltaFunction {
        -char letter_
        -int momentum_val_
        -unsigned int point1_
        -unsigned int point2_
    }

    class ComplexConstant {
        -vector~MathToken~ numerator_
        -optional~vector~MathToken~~ denominator_
    }

    class NumericConstant {
        -int numerator_
        -int denominator_
        +multiply_by(other) void
    }

    Component <|-- Field
    Component <|-- Operator
    Component <|-- Generator
    Component <|-- Constant
    Component <|-- ReservedConstant
    Component <|-- Momentum
    Component <|-- DeltaFunction
    Component <|-- ComplexConstant
    Component <|-- NumericConstant
    Operator o-- Component : argument_
    Expression *-- Component : components_
```

### Ключевые проектные решения, которые работают хорошо (`DONE`)
- [x] **Идиома Copy-and-Swap в `Expression` и `MathToken`**: копирующий конструктор `Expression` клонирует все `Component` через виртуальный `clone()`, поэтому `Expression`, `DiagramBranch` и `Theory` можно безопасно копировать по значению без утечек и разделяемого мутабельного состояния.
- [x] **Итеративный спуск сквозь операторы `D`**: методы `extract_bare_fields()`, `clone_without_operators()` и `get_all_fields_mut()` проходят цепочки вложенных операторов `D(D#(D(...)))` циклом `while` без риска переполнения стека и позволяют мутировать `Field` прямо внутри обертки `Operator` (например, выставлять `qgraf_id` или вызывать `convert_to_source()`).
- [x] **Разделение структурного и топологического равенства**: `Field::is_topologically_equal` сравнивает только `letter_` и `conjugations_`, благодаря чему `Expression::is_topologically_equal` элегантно сопоставляет голую вершину из QGRAF с полной аналитической вершиной теории.
- [x] **Единый вектор `GeneratorIndex { int value; bool is_up; }`**: в `Generator` сохранен точный порядок чередования верхних и нижних индексов (`T^1_2^3`).
- [x] **Zero-allocation словари `dg::core::dict`**: все проверки букв работают через `std::string_view` без аллокаций в куче.

---

## 3. Найденные дефекты и технические долги в `Core`

Несмотря на то что `Core` выглядит наиболее зрелой частью проекта, аудит выявил в нем **14 конкретных проблем** (от критических искажений данных до рисков `nullptr`, потенциальных переполнений и `std::abort()`).

### 3.1. Критические искажения физической модели данных

> [!CAUTION]
> **1. Неверное имя источника духов: `"Jc"` вместо `"jc"` (`dictionaries.cpp`)**
> В `ParticleTraits::is_known`, `is_grassmann_odd`, `is_source` и `get_source_equivalent` источник для поля `C` задан как `"Jc"`. В эталонном выводе целевой программы (`tests/Test_progon/2 петли SQCD (1).txt`) везде используется строчное **`"jc"`** (`jc|_2^6`, `jc#_3^11`, `jc|#_3^9`).

> [!CAUTION]
> **2. Сортировка сопряжений по ASCII ломает порядок `|#` и инвариант равенства (`entities.cpp`)**
> - В конструкторе `Field::Field` вызывается `std::sort(conjugations_.begin(), conjugations_.end())`. Поскольку в таблице ASCII `'#'` (35) идет раньше `'|'` (124), комбинация `C|#` превращается во внутреннем хранении в `{'#', '|'}` и печатается как `C#|` / `Jc#|` вместо эталонного `C|#` / `jc|#`.
> - **Нарушение инварианта внутри самого `Core`**: метод `Field::add_conjugation(char)` добавляет символ через `push_back` **без повторной сортировки**! Если создать `Field("C")` и вызвать `add_conjugation('|'); add_conjugation('#');`, вектор будет `{'|', '#'}`, и `is_topologically_equal` / `is_structurally_equal` вернет **`false`** при сравнении с `Field("C", 0, {'|', '#'})`! Кроме того, классы `Operator` и `Generator` вообще не нормализуют `conjugations_` в своих конструкторах.

> [!WARNING]
> **3. Потеря положения калибровочного индекса (`^` vs `_`) в `Field` (`entities.h`)**
> В отличие от `Generator`, где каждый индекс хранит флаг `bool is_up`, в классе `Field` хранится только беззнаковое число `unsigned int gauge_index_`. Из-за этого поле `F_1_3{-2}` (нижний фундаментальный индекс `_3`, сворачивающийся с верхним `^3` в `T^1_2^3`) теряет информацию о нижнем положении и превращается при выводе в `F_1^3{-2}` (`F_1^9` вместо эталонного `F_1_9`).

> [!WARNING]
> **4. Отсутствие сдвига спинорных индексов у `Operator` (`entities.h/.cpp`)**
> Виртуальный интерфейс `Component::shift_indices(int point_shift, int gauge_shift)` сдвигает только точки и калибровочные индексы. Спинорные индексы `spinor_index_down_` и `spinor_index_up_` у `Operator` **не сдвигаются никогда**, а метода `get_max_spinor_index()` нет. В диаграммах с двумя и более вершинами с производными (`d9`, `d26`) оба набора операторов остаются с индексами `{^1}` и `{_1}`, создавая ложную свертку между разными вершинами (в эталоне во второй вершине стоят `{^2}` и `{_2}`).

> [!WARNING]
> **5. Порча отсутствующих индексов (`0`) при вызове `shift_indices` (`entities.cpp`)**
> В `Field` и `Operator` значение `point_ == 0` и `gauge_index_ == 0` означает **«индекс отсутствует»**. Однако:
> ```cpp
> void Field::shift_indices(int point_shift, int gauge_shift) noexcept {
>     point_ += static_cast<unsigned int>(point_shift);
>     gauge_index_ += static_cast<unsigned int>(gauge_shift);
> }
> ```
> прибавляет сдвиг безусловно! Любое синглетное (бесцветное) поле с `gauge_index_ == 0` или объект без точки `point_ == 0` во второй вершине диаграммы получит фиктивный ненулевой индекс! Сдвигать можно **только** индексы `> 0` (либо хранить опциональные индексы через `std::optional`).

> [!WARNING]
> **6. Потеря степени у `ReservedConstant` (`entities.h`)**
> В пропагаторе калибровочного поля присутствует константа в отрицательной степени `K2^-1{1}`. В классе `ReservedConstant` поля `int power_` нет вообще (хранятся только `letter_`, `number_` и `momentum_val_`), поэтому информация о степени безвозвратно теряется.

### 3.2. Архитектурные и технические дефекты `Core`

7. **Риск переполнения 32-битного `int` в `NumericConstant`**:
   `numerator_` и `denominator_` имеют тип `int` (до $2.14 \times 10^9$). Уже на 2 петлях в `d26` знаменатель достигает $131\,072 = 2^{17}$, а при перемножении `multiply_by` умножение `denominator_ *= other.denominator_` выполняется **до** сокращения на `std::gcd`! На 3–4 петлях с вершинами `1/128` произойдет знаковое переполнение `int` (Undefined Behavior). Необходимо перейти на `std::int64_t` и сокращать крест-накрест через `std::gcd` до умножения.
8. **Коммутативное сравнение в `Expression::is_structurally_equal`**:
   Метод ищет биекцию между компонентами двух `Expression` независимо от порядка. Для выражений с грассманово-нечетными полями или операторами `A * B != B * A` (они отличаются знаком), поэтому структурное равенство не должно игнорировать взаимный порядок антикоммутирующих элементов.
9. **`std::abort()` в конструкторах библиотечных классов**:
   Конструкторы `Field` (`entities.cpp:239`), `Operator` (`entities.cpp:387`), `ReservedConstant` (`entities.cpp:577`), `DeltaFunction` (`entities.cpp:652`) вызывают `std::abort()` при отрицательных аргументах вместо выброса `std::invalid_argument`. Для встраиваемой API-библиотеки аварийное убийство хост-процесса недопустимо.
10. **Дублирование кода и мертвые структуры**:
    - В конструкторе `Field::Field` (`entities.cpp:230-261`) вручную продублирован цикл разложения на простые множители вместо вызова уже существующей функции `factorize_momentum(momentum_val_)` (`entities.cpp:32`).
    - Структура `SyntaxTraits` в `dictionaries.h` и метод `OperatorTraits::supports_spinor_indices` нигде в проекте не вызываются (даже `Lexer` не подключает `dictionaries.h`).
11. **Риск разыменования `nullptr` в `Expression::clone_without_operators()` (`entities.cpp:88-102`) и `extract_bare_fields()` (`entities.cpp:105-123`)**:
    В отличие от `get_all_fields_mut()` (`entities.cpp:210-224`), при спуске по `Operator::get_argument()` не проверяется `current != nullptr`, хотя `Operator::extract_argument()` (`entities.cpp:435`) штатно оставляет внутри оператора `nullptr`. Кроме того, `clone_without_operators()` сейчас нигде не используется.
12. **Отсутствие дедупликации сопряжений в конструкторах**:
    Конструктор `Field::Field` (`entities.cpp:247`) делает `std::sort`, но не `std::unique` (запись `F##` сохранит два `'#'`), хотя `Field::add_conjugation` (`entities.cpp:295`) гарантирует уникальность символов; конструкторы `Operator` и `Generator` вообще не сортируют и не дедуплицируют `conjugations_`.
13. **Заглушки `shift_indices` и `get_max_gauge_index` в `ComplexConstant` (`entities.cpp:740-745`)**:
    Оба метода ничего не делают и возвращают `0`, не пробрасывая вызовы во вложенные `Component` внутри векторов `MathToken`.
14. **Неиспользуемый массив `momentum_factors_` и отсутствие привязки `ReservedConstant` к вершине**:
    Классы `Field`, `ReservedConstant`, `Momentum` и `DeltaFunction` раскладывают импульсы на простые множители при каждом создании, но `get_momentum_factors()` нигде в коде не вызывается; при этом у `ReservedConstant` (`K2{6}`) нет поля `point_`, связывающего константу со своей вершиной при слиянии нескольких вершин.

---

## 4. Чеклист по модулю `Core`

- [x] Базовая иерархия AST `Component` и контейнер `Expression` с глубоким копированием
- [x] Словари `dg::core::dict`
- [x] Топологическое сравнение и извлечение голых полей сквозь операторы `D`
- [x] Исправить `"Jc"` $\to$ `"jc"` (сверив с парсером хост-программы) и порядок канонизации сопряжений (`'|'` перед `'#'`, единая нормализация и дедупликация во всех конструкторах и методах `add_conjugation`)
- [x] Добавить хранение положения индекса (`^` vs `_`) в `Field` (например, `std::optional<GeneratorIndex>` или пару `gauge_index_` + `is_gauge_up_`)
- [x] Добавить `int power_ = 1` в `ReservedConstant` (и согласовать, нужна ли привязка `point_` для `K2{6}`)
- [x] Защитить отсутствующие индексы (`0` / `std::optional`) от сдвига в `shift_indices` (`entities.cpp:359, 487`) и добавить поддержку `spinor_shift` + `get_max_spinor_index()` + `get_max_point()`
- [x] Пробросить `shift_indices` и `get_max_gauge_index` во вложенные `Component` внутри `ComplexConstant` (`entities.cpp:740-745`)
- [x] Добавить проверку `current != nullptr` в `Expression::clone_without_operators()` и `extract_bare_fields()` (`entities.cpp:88-123`)
- [x] Перевести `NumericConstant` на `int64_t` с предварительным сокращением дробей и безопасным `abs()` (`entities.cpp:775, 800`)
- [x] Заменить `std::abort()` на `std::invalid_argument` и убрать дубликат `factorize_momentum` (а также решить судьбу неиспользуемых `momentum_factors_` и `SyntaxTraits`)
