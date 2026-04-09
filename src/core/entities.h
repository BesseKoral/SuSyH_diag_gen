#pragma once

#include <string>   
#include <vector>   
#include <memory>   
#include <optional>
#include <set>
#include <stdexcept>

namespace dg::core {

enum class TermCategory {
    Field,          // Поле
    Source,         // Ток
    Generator,      // Генератор
    Constant,       // Константа
    Fraction,       // Численный коэффициент
    Operator,       // Оператор
    Momentum,       // Импульс
    DeltaFunction   // Дельта-функция
};

/*
 * =======================================================================
 * БАЗОВЫЙ УЗЕЛ ДЕРЕВА (AST)
 * =======================================================================
 * Все сущности в уравнениях (и терминальные листья, и операции) 
 * теперь наследуются от MathNode.
 */
class MathNode {
public:
    virtual ~MathNode() = default;

    // --- ФИЗИЧЕСКИЕ СВОЙСТВА (Для пункта №2 и №4) ---
    // Возвращает true, если объект антикоммутирует (Фермионы, Духи, некоторые D-операторы).
    [[nodiscard]] virtual bool is_grassmann_odd() const = 0;

    // --- ОТСЛЕЖИВАНИЕ ВЕРШИН (Для пункта №5 и №6) ---
    // Привязка узла к конкретной вершине QGRAF (важно для импульсов и констант).
    virtual void set_vertex_id(int id) = 0;
    [[nodiscard]] virtual int get_vertex_id() const = 0;

    // --- ГЕНЕРАЦИЯ ДИАГРАММ ---
    // Увеличивает все индексы (тензорные, нумерацию) на offset (Пункт №5).
    virtual void reindex(int offset) = 0;

    // Глубокое копирование узла. Жизненно необходимо, так как из одного
    // шаблона вершины мы будем плодить множество перестановок!
    [[nodiscard]] virtual std::shared_ptr<MathNode> clone() const = 0;

    [[nodiscard]] virtual std::string to_string() const = 0;
};

// Alias для математического выражения (заменил плоский Sentence).
// Теперь это корень дерева (обычно SumNode или ProductNode).
using Expression = std::shared_ptr<MathNode>;

/*
 * =======================================================================
 * ТЕРМИНАЛЬНЫЕ УЗЛЫ (Листья дерева - конкретные физические сущности)
 * =======================================================================
 */
class FocgmTerm : public MathNode {
protected:
    std::string letterValue;      
    TermCategory categoryType; 
    int vertexId = 0; // Идентификатор вершины QGRAF, к которой привязан терм

public:
    FocgmTerm(std::string letter, TermCategory category);
    
    [[nodiscard]] const std::string& get_letter() const;
    [[nodiscard]] TermCategory get_category() const;

    void set_vertex_id(int id) override;
    [[nodiscard]] int get_vertex_id() const override;
};

// Поля и токи
class FieldTerm : public FocgmTerm {
private:
    int numerationValue;           
    std::set<char> conjugations;
    int pointIndex;                
    int lorenzIndex;               
    int momentumValue;             
    bool isGrassmann; // Явный флаг антикоммутативности

public:
    FieldTerm(std::string letter, TermCategory category, int num, 
              std::set<char> conj, int point, int lorenz, int momentum, bool is_grassmann = false);

    [[nodiscard]] int get_numeration() const;
    [[nodiscard]] const std::set<char>& get_conjugations() const;
    [[nodiscard]] int get_point() const;
    [[nodiscard]] int get_lorenz_index() const;
    [[nodiscard]] int get_momentum() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Генераторы
class GeneratorTerm : public FocgmTerm {
private:
    std::vector<int> lowerIndices; 
    std::vector<int> upperIndices;

public:
    GeneratorTerm(std::string letter, std::vector<int> lower, std::vector<int> upper);

    [[nodiscard]] const std::vector<int>& get_lower_indices() const;
    [[nodiscard]] const std::vector<int>& get_upper_indices() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Константы
class ConstantTerm : public FocgmTerm {
private:
    std::optional<int> numerationValue; 
    std::optional<int> powerValue;      
    std::optional<int> momentumValue;   

public:
    ConstantTerm(std::string letter, std::optional<int> num, 
                 std::optional<int> power, std::optional<int> momentum);

    [[nodiscard]] std::optional<int> get_numeration() const;
    [[nodiscard]] std::optional<int> get_power() const;
    [[nodiscard]] std::optional<int> get_momentum() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Численные дроби и коэффициенты
class FractionTerm : public FocgmTerm {
private:
    int numerator;   
    int denominator; 

public:
    FractionTerm(int num, int den = 1);

    [[nodiscard]] int get_numerator() const;
    [[nodiscard]] int get_denominator() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Операторы
class OperatorTerm : public FocgmTerm {
private:
    std::set<char> conjugations;
    int pointIndex;
    std::optional<int> spinorLower;
    std::optional<int> spinorUpper;
    std::shared_ptr<MathNode> argument; // Теперь может хранить целое поддерево!
    bool isGrassmann;

public:
    OperatorTerm(std::string letter, TermCategory category, 
                 std::set<char> conj, int point, 
                 std::optional<int> spinLow, std::optional<int> spinUp, 
                 std::shared_ptr<MathNode> arg, bool is_grassmann = false);

    [[nodiscard]] const std::set<char>& get_conjugations() const;
    [[nodiscard]] int get_point() const;
    [[nodiscard]] std::optional<int> get_spinor_lower() const;
    [[nodiscard]] std::optional<int> get_spinor_upper() const;
    [[nodiscard]] std::shared_ptr<MathNode> get_argument() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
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

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Дельта-функции
class DeltaFunctionTerm : public FocgmTerm {
private:
    int momentumValue;
    int point1;
    int point2;

public:
    DeltaFunctionTerm(std::string letter, int momentum, int p1, int p2);

    [[nodiscard]] int get_momentum() const;
    [[nodiscard]] int get_point1() const;
    [[nodiscard]] int get_point2() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

/*
 * =======================================================================
 * КОМПОЗИТНЫЕ УЗЛЫ (Математические операции)
 * =======================================================================
 */

// Узел умножения (заменяет Sentence для цепочек множителей)
class ProductNode : public MathNode {
private:
    std::vector<std::shared_ptr<MathNode>> operands;
    int overallSign = 1; // Учет знака от перестановки грассмановых переменных

public:
    ProductNode() = default;
    explicit ProductNode(std::vector<std::shared_ptr<MathNode>> ops);

    void add_operand(std::shared_ptr<MathNode> op);
    void flip_sign();
    [[nodiscard]] int get_sign() const;
    [[nodiscard]] const std::vector<std::shared_ptr<MathNode>>& get_operands() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void set_vertex_id(int id) override;
    [[nodiscard]] int get_vertex_id() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

// Узел сложения (для суммирования слагаемых, например, при перестановках)
class SumNode : public MathNode {
private:
    std::vector<std::shared_ptr<MathNode>> operands;

public:
    SumNode() = default;
    explicit SumNode(std::vector<std::shared_ptr<MathNode>> ops);

    void add_operand(std::shared_ptr<MathNode> op);
    [[nodiscard]] const std::vector<std::shared_ptr<MathNode>>& get_operands() const;

    [[nodiscard]] bool is_grassmann_odd() const override;
    void set_vertex_id(int id) override;
    [[nodiscard]] int get_vertex_id() const override;
    void reindex(int offset) override;
    [[nodiscard]] std::shared_ptr<MathNode> clone() const override;
    [[nodiscard]] std::string to_string() const override;
};

/*
 * =======================================================================
 * КОНТЕЙНЕРЫ ТЕОРИИ
 * =======================================================================
 */

class Propagator {
private:
    Expression fieldsProduct;
    Expression mathExpression;

public:
    Propagator(Expression fields, Expression expression);

    [[nodiscard]] const Expression& get_fields_product() const;
    [[nodiscard]] const Expression& get_expression() const;
};

class Vertex {
private:
    Expression vertexExpression; 

public:
    explicit Vertex(Expression expression);
    [[nodiscard]] const Expression& get_expression() const;
};

class ProcessType {
private:
    Expression lines; // Обычно это ProductNode входящих и выходящих линий

public:
    explicit ProcessType(Expression processLines);
    [[nodiscard]] const Expression& get_all_lines() const;
    
    // Внимание: логика этих методов изменится, так как теперь 
    // нужно обходить дерево (ProductNode), а не плоский вектор.
    [[nodiscard]] std::vector<std::shared_ptr<FieldTerm>> get_incoming_lines() const;
    [[nodiscard]] std::vector<std::shared_ptr<FieldTerm>> get_outgoing_lines() const;
};

class Theory {
private:
    ProcessType theoryType;
    std::optional<std::string> filterS;
    std::optional<std::string> filterH;
    std::vector<std::string> configOptions;
    int loopsCount = 0;
    int orderValue = 0;
    
    std::vector<Propagator> theoryPropagators;
    std::vector<Vertex> theoryVertexes;

public:
    Theory() : theoryType(ProcessType(std::make_shared<ProductNode>())) {}

    void set_type(ProcessType type);
    void set_filter_s(std::string filter);
    void set_filter_h(std::string filter);
    void add_option(std::string option);
    void set_loops(int loops);
    void set_order(int order);
    
    void add_propagator(Propagator prop);
    void add_vertex(Vertex vert);

    [[nodiscard]] const ProcessType& get_type() const;
    [[nodiscard]] int get_loops() const;
    [[nodiscard]] int get_order() const;
    [[nodiscard]] const std::vector<Propagator>& get_propagators() const;
    [[nodiscard]] const std::vector<Vertex>& get_vertexes() const;
};

} // namespace dg::core