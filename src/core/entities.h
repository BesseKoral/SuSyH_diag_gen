#pragma once

#include <string>   
#include <vector>   
#include <memory>   
#include <optional>
#include <set>

namespace dg::core {

enum class TermCategory {
    Field,          // Поле
    Source,         // Ток
    Generator,      // Генератор
    Constant,       // Константа
    Fraction,       // Численный коэффициент (дробь или целое число)
    Operator,       // Оператор
    Momentum,       // Импульс
    DeltaFunction   // Дельта-функция
};

/*
 * Это "родительский" класс для всех остальных. Никто не может создать просто "FocgmTerm", 
 * можно создать только его наследников (FieldTerm, OperatorTerm и т.д.).
 */
class FocgmTerm {
protected:
    std::string letterValue;      
    TermCategory categoryType; 

public:
    FocgmTerm(std::string letter, TermCategory category);
    
    // Если мы удаляем наследника (например, Поле) через указатель на этот базовый класс, 
    // "virtual" гарантирует, что память очистится правильно и без утечек.
    virtual ~FocgmTerm() = default;

    // [[nodiscard]] 
    // Он говорит: "Если кто-то вызовет этот метод, он ОБЯЗАН сохранить или использовать результат".
    // Если написать просто `term.get_letter();` и не присвоить это переменной — программа не скомпилируется.
    [[nodiscard]] const std::string& get_letter() const;
    [[nodiscard]] TermCategory get_category() const;

    // virtual ... = 0; означает "чисто виртуальная функция".
    // Это обязывает каждого наследника НАПИСАТЬ СВОЮ собственную реализацию to_string().
    [[nodiscard]] virtual std::string to_string() const = 0;
};

// Alias для того, что бы не писать каждый раз длинную строку. 
using Sentence = std::vector<std::shared_ptr<FocgmTerm>>;

// Поля и токи
class FieldTerm : public FocgmTerm {
private:
    int numerationValue;           // Цифра после буквы (например, 1 в F1)
    std::set<char> conjugations;// Сопряжения (например, "#" или "|#")
    int pointIndex;                // Точка _ (физическая точка графа!)
    int lorenzIndex;               
    int momentumValue;             

public:
    FieldTerm(std::string letter, 
              TermCategory category, 
              int num, 
              std::set<char> conj,
              int point, int lorenz, 
              int momentum);

    [[nodiscard]] int get_numeration() const;
    [[nodiscard]] const std::set<char>& get_conjugations() const;
    [[nodiscard]] int get_point() const;
    [[nodiscard]] int get_lorenz_index() const;
    [[nodiscard]] int get_momentum() const;

    // override — означает "я переписываю виртуальный метод родителя под себя".
    [[nodiscard]] std::string to_string() const override;
};


//Генераторы
class GeneratorTerm : public FocgmTerm {
private:
    // Тензорных индексов может быть несколько, поэтому используем массивы (vector).
    std::vector<int> lowerIndices; 
    std::vector<int> upperIndices;

public:
    GeneratorTerm(std::string letter, std::vector<int> lower, std::vector<int> upper);

    [[nodiscard]] const std::vector<int>& get_lower_indices() const;
    [[nodiscard]] const std::vector<int>& get_upper_indices() const;

    [[nodiscard]] std::string to_string() const override;
};

// Константы
class ConstantTerm : public FocgmTerm {
private:
    // std::optional - контейнер, в которой может лежать число,а может быть пусто (std::nullopt). 
    // Например, у "i" нет степени, значит powerValue будет пустым
    std::optional<int> numerationValue; 
    std::optional<int> powerValue;      
    std::optional<int> momentumValue;   

public:
    ConstantTerm(std::string letter, std::optional<int> num, 
                 std::optional<int> power, std::optional<int> momentum);

    [[nodiscard]] std::optional<int> get_numeration() const;
    [[nodiscard]] std::optional<int> get_power() const;
    [[nodiscard]] std::optional<int> get_momentum() const;

    [[nodiscard]] std::string to_string() const override;
};

// Численные дроби и коэффициенты (например: 2, 1/16, -1/4)
class FractionTerm : public FocgmTerm {
private:
    int numerator;   // Числитель (хранит и знак выражения, например -1)
    int denominator; // Знаменатель (например 16. Если число целое, то 1)

public:
    // Конструктор. В letter базового класса можно передавать пустую строку "", 
    // так как буквы у числа нет.
    FractionTerm(int num, int den = 1);

    [[nodiscard]] int get_numerator() const;
    [[nodiscard]] int get_denominator() const;

    [[nodiscard]] std::string to_string() const override;
};

// Операторы
class OperatorTerm : public FocgmTerm {
private:
    std::set<char> conjugations;
    int pointIndex;
    std::optional<int> spinorLower;
    std::optional<int> spinorUpper;
    
    // Храним один указатель на базовый класс, это аргумент
    std::shared_ptr<FocgmTerm> argument; 

public:
    OperatorTerm(std::string letter, TermCategory category, 
                 std::set<char> conj, int point, 
                 std::optional<int> spinLow, std::optional<int> spinUp, 
                 std::shared_ptr<FocgmTerm> arg);

    [[nodiscard]] const std::set<char>& get_conjugations() const;
    [[nodiscard]] int get_point() const;
    [[nodiscard]] std::optional<int> get_spinor_lower() const;
    [[nodiscard]] std::optional<int> get_spinor_upper() const;
    [[nodiscard]] std::shared_ptr<FocgmTerm> get_argument() const;
    [[nodiscard]] std::string to_string() const override;
};

// Импульсы
class MomentumTerm : public FocgmTerm {
private:
    int momentumValue;
    int powerValue;

public:
    MomentumTerm(std::string letter, int momentum, int power);

    [[nodiscard]] int get_momentum() const;
    [[nodiscard]] int get_power() const;

    [[nodiscard]] std::string to_string() const override;
};

// Дельта-функции
class DeltaFunctionTerm : public FocgmTerm {
private:
    int momentumValue;
    // Дельта функция связывает две точки пространства, поэтому тут две переменные.
    int point1;
    int point2;

public:
    DeltaFunctionTerm(std::string letter, int momentum, int p1, int p2);

    [[nodiscard]] int get_momentum() const;
    [[nodiscard]] int get_point1() const;
    [[nodiscard]] int get_point2() const;

    [[nodiscard]] std::string to_string() const override;
};

// Класс целого пропагатора
class Propagator {
private:
    // Пропагатор во входном файле задается двумя строками.
    // Первая строка — произведение полей, вторая — сама формула.
    // Мы храним их как два "Предложения".
    Sentence fieldsProduct;
    Sentence mathExpression;

public:
    Propagator(Sentence fields, Sentence expression);

    [[nodiscard]] const Sentence& get_fields_product() const;
    [[nodiscard]] const Sentence& get_expression() const;
};

class Vertex {
private:
    Sentence vertexExpression; // У вершины только одна строка (формула)

public:
    // explicit запрещает компилятору превращать обычный Sentence в Vertex.
    // Вершину можно создать только явно написав: Vertex(mySentence);
    explicit Vertex(Sentence expression);

    [[nodiscard]] const Sentence& get_expression() const;
};


//Входящие и выходящие линии, Type из исходного файла
class ProcessType {
private:
    Sentence lines;

public:
    explicit ProcessType(Sentence processLines);

    [[nodiscard]] const Sentence& get_all_lines() const;

    // Метод для получения входящих линий (импульс < 0)
    [[nodiscard]] Sentence get_incoming_lines() const;

    // Метод для получения выходящих линий (импульс > 0)
    [[nodiscard]] Sentence get_outgoing_lines() const;
};

/*
 * Класс Теории
 * В этом классе лежит весь распарсенный текстовый файл.
 */
class Theory {
private:
    ProcessType theoryType;
    std::optional<std::string> filterS; // optional, так как фильтра может не быть в файле
    std::optional<std::string> filterH;
    std::vector<std::string> configOptions; // Опций может быть несколько, поэтому массив (vector)
    int loopsCount;
    int orderValue;
    
    // Главные данные — списки всех пропагаторов и всех вершин
    std::vector<Propagator> theoryPropagators;
    std::vector<Vertex> theoryVertexes;

public:
    // Стандартный пустой конструктор.
    Theory();

    // Сеттеры — методы для записи данных внутрь класса при парсинге.
    void set_type(ProcessType type);
    void set_filter_s(std::string filter);
    void set_filter_h(std::string filter);
    void add_option(std::string option);
    void set_loops(int loops);
    void set_order(int order);
    
    void add_propagator(Propagator prop);
    void add_vertex(Vertex vert);

    // Геттеры — для того, чтобы потом передать эти данные в модуль Qgraf.
    [[nodiscard]] const ProcessType& get_type() const;
    [[nodiscard]] int get_loops() const;
    [[nodiscard]] int get_order() const;
    [[nodiscard]] const std::vector<Propagator>& get_propagators() const;
    [[nodiscard]] const std::vector<Vertex>& get_vertexes() const;
};

} // namespace dg::core