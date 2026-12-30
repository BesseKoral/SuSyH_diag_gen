#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

#include "io/lexer.h"
#include "io/qgraf_parser.h"
#include "io/serializer.h"
#include "io/theory_parser.h"
#include "support/sqcd_reference_loader.h"

namespace {

// ============================================================================
// Пункт 2.1: Исправление Lexer::is_end() при кэшированном peeked_token_ (B-25)
// ============================================================================

TEST(IoItem2_1, LexerIsEndReturnsFalseWhilePeekedLastTokenRemainsUnconsumed) {
    using namespace dg::io;

    // Строка заканчивается токеном "3" вплотную к концу буфера
    Lexer lexer("F{1}3", 7);
    EXPECT_FALSE(lexer.is_end());

    EXPECT_EQ(lexer.get_next_token().value, "F");
    EXPECT_EQ(lexer.get_next_token().type, TokenType::LBrace);
    EXPECT_EQ(lexer.get_next_token().value, "1");
    EXPECT_EQ(lexer.get_next_token().type, TokenType::RBrace);

    // Подсматриваем последний токен "3": курсор буфера дошел до конца строки,
    // но сам токен еще лежит в peeked_token_ и НЕ должен теряться!
    const Token peeked = lexer.peek_token();
    EXPECT_EQ(peeked.type, TokenType::Number);
    EXPECT_EQ(peeked.value, "3");
    EXPECT_EQ(peeked.line, 7U);
    EXPECT_EQ(peeked.column, 5U);
    EXPECT_FALSE(lexer.is_end());

    // Только после реального извлечения последнего токена поток завершен
    const Token consumed = lexer.get_next_token();
    EXPECT_EQ(consumed.type, TokenType::Number);
    EXPECT_EQ(consumed.value, "3");
    EXPECT_TRUE(lexer.is_end());

    const Token eof = lexer.peek_token();
    EXPECT_EQ(eof.type, TokenType::EndOfExpression);
    EXPECT_TRUE(lexer.is_end());
}

TEST(IoItem2_1, LexerHandlesTrailingWhitespaceAndUnknownSymbolsCleanly) {
    using namespace dg::io;

    Lexer ws_lexer("  V   \t\r ", 3);
    EXPECT_FALSE(ws_lexer.is_end());
    const Token id = ws_lexer.get_next_token();
    EXPECT_EQ(id.type, TokenType::Identifier);
    EXPECT_EQ(id.value, "V");
    EXPECT_EQ(id.column, 3U);
    EXPECT_TRUE(ws_lexer.is_end());
    EXPECT_EQ(ws_lexer.get_next_token().type, TokenType::EndOfExpression);

    Lexer unk_lexer("@", 1);
    const Token unk = unk_lexer.get_next_token();
    EXPECT_EQ(unk.type, TokenType::Unknown);
    EXPECT_EQ(unk.value, "@");
    EXPECT_TRUE(unk_lexer.is_end());
}

// ============================================================================
// Пункт 2.2: Строгая грамматика ExpressionParser и TheoryParser
// ============================================================================

TEST(IoItem2_2, ExpressionParserRequiresMandatoryAsteriskAndRejectsFieldPowerInBraces) {
    using dg::io::ExpressionParser;

    // Пропущена '*' перед хвостовой цифрой '3' (баг B-18 + B-25) -> обязана бросаться ошибка!
    EXPECT_THROW(static_cast<void>(ExpressionParser("F_1^1{1}3", 1).parse_expression()), std::runtime_error);
    // Пропущена '*' между двумя полями
    EXPECT_THROW(static_cast<void>(ExpressionParser("F#_1^1{-1} F_1^1{1}", 1).parse_expression()), std::runtime_error);
    // Висящая '*' в конце строки
    EXPECT_THROW(static_cast<void>(ExpressionParser("F#_1^1{-1}*", 1).parse_expression()), std::runtime_error);
    // Пустая строка
    EXPECT_THROW(static_cast<void>(ExpressionParser("   ", 1).parse_expression()), std::runtime_error);
    // Запрещена степень внутри фигурных скобок импульса поля F{1^-2}
    EXPECT_THROW(static_cast<void>(ExpressionParser("F_1^1{1^-2}", 1).parse_expression()), std::runtime_error);
}

TEST(IoItem2_2, ExpressionParserSupportsSpinorOrderUnaryPlusAndMultiDigitDeltaPoints) {
    using namespace dg::core;
    using dg::io::ExpressionParser;

    // Произвольный порядок {_1^2} и {^2_1} у оператора D
    const Expression op_down_up = ExpressionParser("D_1{_1^2}(V_1^1{6})", 1).parse_expression();
    const Expression op_up_down = ExpressionParser("D_1{^2_1}(V_1^1{6})", 1).parse_expression();
    EXPECT_TRUE(op_down_up.is_structurally_equal(op_up_down));
    EXPECT_THROW(static_cast<void>(ExpressionParser("D_1{}(V_1^1{6})", 1).parse_expression()), std::runtime_error);

    // Унарный '+' в импульсе I{+1^+2} и пустые скобки K1{} в сложных константах
    const Expression mom_plus = ExpressionParser("I{+1^+2}*<K1{}+I{1^2}>/<K2{}>", 1).parse_expression();
    ASSERT_EQ(mom_plus.get_components().size(), 2U);
    const auto* mom = static_cast<const Momentum*>(mom_plus.get_components()[0].get());
    EXPECT_EQ(mom->get_momentum_value(), 1);
    EXPECT_EQ(mom->get_power(), 2);

    // Многозначные точки дельта-функции через запятую {1,10} и {10,12}, наряду со стандартным {12}
    const Expression deltas = ExpressionParser("d_{1}{12}*d_{1}{1,10}*d_{-3}{10,12}", 1).parse_expression();
    ASSERT_EQ(deltas.get_components().size(), 3U);
    const auto* d0 = static_cast<const DeltaFunction*>(deltas.get_components()[0].get());
    const auto* d1 = static_cast<const DeltaFunction*>(deltas.get_components()[1].get());
    const auto* d2 = static_cast<const DeltaFunction*>(deltas.get_components()[2].get());
    EXPECT_EQ(d0->get_point1(), 1U);
    EXPECT_EQ(d0->get_point2(), 2U);
    EXPECT_EQ(d1->get_point1(), 1U);
    EXPECT_EQ(d1->get_point2(), 10U);
    EXPECT_EQ(d2->get_point1(), 10U);
    EXPECT_EQ(d2->get_point2(), 12U);

    // Трехзначное {110} без запятой неоднозначно -> должно отвергаться
    EXPECT_THROW(static_cast<void>(ExpressionParser("d_{1}{110}", 1).parse_expression()), std::runtime_error);
}

TEST(IoItem2_2, TheoryParserPreservesRawHostFilterAndRejectsMalformedSections) {
    using dg::io::TheoryParser;

    // Реальный транзитный FilterS из исходного ТЗ с хвостовым параметром '3' без '*' обязан сохраниться без падения!
    const std::string valid_with_raw_filter =
        "Type:\nF#_1^1{-1}*F_1^1{1}\n"
        "FilterS:\nF#_1^1{6}*V_6^1{-5}3\n"
        "Option:\nYukawa\n"
        "Loops:\n2\nOrder:\n4\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";

    const dg::core::Theory parsed = TheoryParser(valid_with_raw_filter).parse();
    ASSERT_TRUE(parsed.raw_filter_s.has_value());
    ASSERT_EQ(parsed.raw_filter_s->size(), 1U);
    EXPECT_EQ(parsed.raw_filter_s->front(), "F#_1^1{6}*V_6^1{-5}3");
    EXPECT_FALSE(parsed.raw_filter_h.has_value());
    ASSERT_EQ(parsed.options.size(), 1U);
    EXPECT_EQ(parsed.options.front(), "Yukawa");

    // 1. Пустой файл
    EXPECT_THROW(static_cast<void>(TheoryParser("  \n\t ").parse()), std::runtime_error);

    // 2. Опечатка в заголовке секции (Vertices: вместо Vertexes:)
    const std::string typo_vertices =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertices:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(typo_vertices).parse()), std::runtime_error);

    // 3. Мусорный хвост в Loops ("2abc") и отрицательный Order ("-1")
    const std::string garbage_loops =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n2abc\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(garbage_loops).parse()), std::runtime_error);

    const std::string negative_order =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n2\nOrder:\n-1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(negative_order).parse()), std::runtime_error);

    // 4. Одновременное присутствие FilterS: и FilterH:
    const std::string both_filters =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nFilterS:\nF_1^1{1}\nFilterH:\nF_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(both_filters).parse()), std::runtime_error);

    // 5. Нечетное число строк в Propagators:
    const std::string odd_propagators =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(odd_propagators).parse()), std::runtime_error);

    // 6. Отсутствие обязательной секции Vertexes:
    const std::string missing_vertexes =
        "Type:\nF#_1^1{-1}*F_1^1{1}\nLoops:\n1\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*I{1^-2}*d_{1}{12}\n";
    EXPECT_THROW(static_cast<void>(TheoryParser(missing_vertexes).parse()), std::runtime_error);
}

TEST(IoItem2_2, ExpressionParserSupportsNumberedFieldsAndRejectsSeparatedOrZeroSuffixes) {
    using namespace dg::core;
    using dg::io::ExpressionParser;
    using dg::io::Serializer;

    // 1. Позитивные случаи: F1, F2, F12, F1#_1^1{-1}, jc1 и их точный Round-Trip
    const Expression expr = ExpressionParser("F1#_1^1{-1}*F2_2_3{1}*F12{6}*jc1|#_4^5{-2}", 1).parse_expression();
    ASSERT_EQ(expr.get_components().size(), 4U);

    const auto* f1 = static_cast<const Field*>(expr.get_components()[0].get());
    EXPECT_EQ(f1->get_letter(), "F");
    EXPECT_EQ(f1->get_number(), 1);
    EXPECT_EQ((f1->get_conjugations()), (std::vector<char>{'#'}));
    EXPECT_EQ(f1->get_point(), 1U);
    EXPECT_EQ(f1->get_gauge_index(), 1U);
    EXPECT_TRUE(f1->is_gauge_up());
    EXPECT_EQ(f1->get_momentum_value(), -1);

    const auto* f2 = static_cast<const Field*>(expr.get_components()[1].get());
    EXPECT_EQ(f2->get_letter(), "F");
    EXPECT_EQ(f2->get_number(), 2);
    EXPECT_EQ(f2->get_point(), 2U);
    EXPECT_EQ(f2->get_gauge_index(), 3U);
    EXPECT_FALSE(f2->is_gauge_up());
    EXPECT_EQ(f2->get_momentum_value(), 1);

    const auto* f12 = static_cast<const Field*>(expr.get_components()[2].get());
    EXPECT_EQ(f12->get_letter(), "F");
    EXPECT_EQ(f12->get_number(), 12);
    EXPECT_EQ(f12->get_momentum_value(), 6);

    const auto* jc1 = static_cast<const Field*>(expr.get_components()[3].get());
    EXPECT_EQ(jc1->get_letter(), "jc");
    EXPECT_EQ(jc1->get_number(), 1);
    EXPECT_TRUE(jc1->is_source());
    EXPECT_TRUE(jc1->is_grassmann_odd());
    EXPECT_EQ((jc1->get_conjugations()), (std::vector<char>{'|', '#'}));

    EXPECT_EQ(Serializer::to_string(expr), "F1#_1^1{-1}*F2_2_3{1}*F12{6}*jc1|#_4^5{-2}");

    // 2. Негативные случаи: пробел "F 1", явный ноль "F0"/"F00", переполнение int
    EXPECT_THROW(static_cast<void>(ExpressionParser("F 1", 1).parse_expression()), std::runtime_error);
    EXPECT_THROW(static_cast<void>(ExpressionParser("F0", 1).parse_expression()), std::runtime_error);
    EXPECT_THROW(static_cast<void>(ExpressionParser("F00_1{1}", 1).parse_expression()), std::runtime_error);
    EXPECT_THROW(static_cast<void>(ExpressionParser("F99999999999999", 1).parse_expression()), std::runtime_error);
}

TEST(IoItem2_2, TheoryParserTracksExplicitOrderPresence) {
    using dg::io::Serializer;
    using dg::io::TheoryParser;

    const std::string with_order_zero =
        "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nLoops:\n1\nOrder:\n0\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e^0*y^1^2^3*F_1_1{6}*F_1_2{-3}*F_1_3{-2}\n";
    const dg::core::Theory parsed_zero = TheoryParser(with_order_zero).parse();
    EXPECT_EQ(parsed_zero.order, 0);
    EXPECT_TRUE(parsed_zero.has_order);

    const std::string serialized_zero = Serializer::to_string(parsed_zero);
    EXPECT_EQ(serialized_zero, with_order_zero);
    EXPECT_NE(serialized_zero.find("Order:\n0\n"), std::string::npos);
    const dg::core::Theory reparsed_zero = TheoryParser(serialized_zero).parse();
    EXPECT_EQ(reparsed_zero.order, 0);
    EXPECT_TRUE(reparsed_zero.has_order);

    const std::string without_order =
        "Type:\nF#_1^1{-1}*F_1_1{1}\nOption:\nLoops:\n1\n"
        "Propagators:\nF#_1^1{1}*F_2^1{1}\n-1/4*i*e^0*I{1^-2}*D_1(D#_2(d_{1}{12}))\n"
        "Vertexes:\n1/6*i*e^0*y^1^2^3*F_1_1{6}*F_1_2{-3}*F_1_3{-2}\n";
    const dg::core::Theory parsed_omitted = TheoryParser(without_order).parse();
    EXPECT_EQ(parsed_omitted.order, 0);
    EXPECT_FALSE(parsed_omitted.has_order);

    const std::string serialized_omitted = Serializer::to_string(parsed_omitted);
    EXPECT_EQ(serialized_omitted, without_order);
    EXPECT_EQ(serialized_omitted.find("Order:"), std::string::npos);
    const dg::core::Theory reparsed_omitted = TheoryParser(serialized_omitted).parse();
    EXPECT_EQ(reparsed_omitted.order, 0);
    EXPECT_FALSE(reparsed_omitted.has_order);
}

// ============================================================================
// Пункт 2.3: Усиление QgrafParser (многострочный *vx, суффиксы _b/_c и маркер эпилога)
// ============================================================================

TEST(IoItem2_3, QgrafParserHandlesMultilineVerticesAndCompactConjugationSuffixes) {
    using dg::io::QgrafParser;

    const std::string qgraf_out =
        "*--#[ d1:\n"
        "1/48\n"
        "*vx(F_c(-1), F(-3),\n"
        "    C_b_c(1), C(1),\n"
        "    C_c(2), C_b(2),\n"
        "    V(3), V(3))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n";

    const auto diags = QgrafParser(qgraf_out).parse();
    ASSERT_EQ(diags.size(), 1U);
    EXPECT_EQ(diags[0].name, "d1");
    EXPECT_EQ(diags[0].symmetry_factor.get_numerator(), 1);
    EXPECT_EQ(diags[0].symmetry_factor.get_denominator(), 48);
    ASSERT_EQ(diags[0].vertices.size(), 1U);
    ASSERT_EQ(diags[0].vertices[0].get_components().size(), 8U);

    const auto* c_bc = static_cast<const dg::core::Field*>(diags[0].vertices[0].get_components()[2].get());
    EXPECT_EQ(c_bc->get_letter(), "C");
    EXPECT_EQ((c_bc->get_conjugations()), (std::vector<char>{'|', '#'}));
    ASSERT_TRUE(c_bc->get_qgraf_id().has_value());
    EXPECT_EQ(*c_bc->get_qgraf_id(), 1);

    // Валидный результат с 0 диаграмм (например, процесс запрещен), но с маркером эпилога # QGRAF_END
    const auto empty_valid = QgrafParser("# QGRAF_END\n").parse();
    EXPECT_TRUE(empty_valid.empty());
}

TEST(IoItem2_3, QgrafParserRejectsTruncatedOutputWithoutEpilogueAndUnknownSuffixes) {
    using dg::io::QgrafParser;

    // 1. Обрезанный или пустой файл без # QGRAF_END / # end (имитация падения QGRAF через Fortran stop с exit 0)
    EXPECT_THROW(static_cast<void>(QgrafParser("").parse()), std::runtime_error);
    const std::string missing_epilogue =
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_c(-1), V(1), F(2))\n"
        "*--#] d1:\n";
    EXPECT_THROW(static_cast<void>(QgrafParser(missing_epilogue).parse()), std::runtime_error);

    // 2. Незакрытый блок диаграммы *--#[ без *--#]
    const std::string unclosed_block =
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_c(-1), V(1), F(2))\n"
        "# QGRAF_END\n";
    EXPECT_THROW(static_cast<void>(QgrafParser(unclosed_block).parse()), std::runtime_error);

    // 3. Незакрытая скобка в *vx(...) перед концом блока
    const std::string unclosed_vx =
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_c(-1), V(1)\n"
        "*--#] d1:\n"
        "# QGRAF_END\n";
    EXPECT_THROW(static_cast<void>(QgrafParser(unclosed_vx).parse()), std::runtime_error);

    // 4. Неизвестный суффикс после '_'
    const std::string unknown_suffix =
        "*--#[ d1:\n"
        "1\n"
        "*vx(F_weird(-1), V(1), F(2))\n"
        "*--#] d1:\n"
        "# QGRAF_END\n";
    EXPECT_THROW(static_cast<void>(QgrafParser(unknown_suffix).parse()), std::runtime_error);
}

// ============================================================================
// Пункт 2.4: Реализация боевого сериализатора dg::io::Serializer (все 9 классов AST)
// ============================================================================

TEST(IoItem2_4, SerializerFormatsAllNineAstComponentsFaithfully) {
    using namespace dg::core;
    using dg::io::SerializeOptions;
    using dg::io::Serializer;

    // 1. NumericConstant
    EXPECT_EQ(Serializer::to_string(NumericConstant(1, 1)), "1");
    EXPECT_EQ(Serializer::to_string(NumericConstant(-1, 1)), "-1");
    EXPECT_EQ(Serializer::to_string(NumericConstant(-1, 48)), "-1/48");

    // 2. Constant (включая e^0 в пропагаторах)
    EXPECT_EQ(Serializer::to_string(Constant('i', 1)), "i");
    EXPECT_EQ(Serializer::to_string(Constant('e', 0)), "e^0");
    EXPECT_EQ(Serializer::to_string(Constant('e', 4)), "e^4");

    // 3. ReservedConstant
    EXPECT_EQ(Serializer::to_string(ReservedConstant('K', 1, 0, 1)), "K1");
    EXPECT_EQ(Serializer::to_string(ReservedConstant('K', 2, 6, 1)), "K2{6}");
    EXPECT_EQ(Serializer::to_string(ReservedConstant('K', 2, 1, -1)), "K2^-1{1}");

    // 4. ComplexConstant
    const Expression cx_expr = dg::io::ExpressionParser("<K1+I{1^2}>/<K2{6}-K1>", 1).parse_expression();
    EXPECT_EQ(Serializer::to_string(cx_expr), "<K1+I{1^2}>/<K2{6}-K1>");

    // 5. Generator
    const Expression gen_expr = dg::io::ExpressionParser("T^1_2^3*f^4^5^6*y#_1_2_3", 1).parse_expression();
    EXPECT_EQ(Serializer::to_string(gen_expr), "T^1_2^3*f^4^5^6*y#_1_2_3");

    // 6. Momentum & 7. DeltaFunction (однозначные {12} и многозначные {1,10})
    const Expression kin_expr = dg::io::ExpressionParser("I{1^-2}*d_{1}{12}*d_{-3}{1,10}", 1).parse_expression();
    EXPECT_EQ(Serializer::to_string(kin_expr), "I{1^-2}*d_{1}{12}*d_{-3}{1,10}");

    // 8. Field: без [qgraf_id] по умолчанию и с [qgraf_id] в режиме отладки; сохранение нижнего _ и |#
    Field ghost_src("jc", 0, {'#', '|'}, 3, 9, -11, 4, true);
    EXPECT_EQ(Serializer::to_string(ghost_src), "jc|#_3^9{-11}");
    EXPECT_EQ(Serializer::to_string(ghost_src, SerializeOptions{true}), "[4]jc|#_3^9{-11}");

    Field lower_quark("F", 0, {}, 1, 9, 1, -3, false);
    EXPECT_EQ(Serializer::to_string(lower_quark), "F_1_9{1}");
    EXPECT_EQ(Serializer::to_string(lower_quark, SerializeOptions{true}), "[-3]F_1_9{1}");

    // Краевой случай: поле без точки (point == 0), но с нижним калибровочным индексом -> F_0_3
    Field no_point_lower("F", 0, {}, 0, 3, 1, std::nullopt, false);
    EXPECT_EQ(Serializer::to_string(no_point_lower), "F_0_3{1}");
    EXPECT_TRUE(no_point_lower.is_structurally_equal(
        *dg::io::ExpressionParser(Serializer::to_string(no_point_lower), 1).parse_expression().get_components()[0]
    ));

    // 9. Operator: единая пара фигурных скобок {_1^2} при двух спинорных индексах
    Operator bispinor("D", {}, 1, 1, 2, std::make_unique<Field>("J", 0, std::vector<char>{}, 1, 8, 77));
    EXPECT_EQ(Serializer::to_string(bispinor), "D_1{_1^2}(J_1^8{77})");

    // Пустой аргумент Operator безопасно бросает std::logic_error вместо UB
    auto extracted = bispinor.extract_argument();
    ASSERT_NE(extracted, nullptr);
    EXPECT_THROW(static_cast<void>(Serializer::to_string(bispinor)), std::logic_error);
}

// ============================================================================
// Пункт 2.5: Золотой кросс-тест Round-Trip на всех 329 реальных выражениях
//            эталона 2-петлевой SQCD (1 Type + 8 Propagators + 14 Vertexes + 306 слагаемых)
// ============================================================================

TEST(IoItem2_5, GoldenRoundTripMatchesAll329ExpressionsInSqcdReferenceByteForByte) {
    using dg::io::ExpressionParser;
    using dg::io::Serializer;
    using dg::io::TheoryParser;

    const auto ref = dg::test_support::load_sqcd_2loop_reference();
    ASSERT_EQ(ref.reference_terms.size(), 306U);

    // 1. Полный посимвольный Round-Trip всего входного блока Theory (включая все секции)
    const dg::core::Theory theory = TheoryParser(ref.theory_input).parse();
    EXPECT_EQ(Serializer::to_string(theory), ref.theory_input);

    // Собираем все 1 + 8 + 14 + 306 = 329 строк выражений хост-программы
    std::vector<std::string> all_expressions;
    all_expressions.reserve(329);
    all_expressions.push_back(Serializer::to_string(theory.type));
    for (const auto& prop : theory.propagators) {
        all_expressions.push_back(Serializer::to_string(prop.fields));
        all_expressions.push_back(Serializer::to_string(prop.analytical_part));
    }
    for (const auto& v : theory.vertexes) {
        all_expressions.push_back(Serializer::to_string(v.content));
    }
    for (const auto& term : ref.reference_terms) {
        all_expressions.push_back(term);
    }
    ASSERT_EQ(all_expressions.size(), 329U);

    // 2. Посимвольный и структурный AST Round-Trip на каждой из 329 строк
    for (size_t idx = 0; idx < all_expressions.size(); ++idx) {
        const std::string& original_line = all_expressions[idx];
        const dg::core::Expression parsed_once = ExpressionParser(original_line, idx + 1).parse_expression();
        const std::string serialized = Serializer::to_string(parsed_once);
        EXPECT_EQ(serialized, original_line) << "Несовпадение Round-Trip на строке #" << idx;

        const dg::core::Expression parsed_twice = ExpressionParser(serialized, idx + 1).parse_expression();
        EXPECT_TRUE(parsed_once.is_structurally_equal(parsed_twice))
            << "Нарушение AST-инвариантности на строке #" << idx;
    }

    // 3. Посимвольный Round-Trip Theory с транзитным FilterS: (...*V_6^1{-5}3) и несколькими Option:
    const std::string theory_with_raw_filter =
        "Type:\nF#_1^1{-1}*F_1^1{1}\n"
        "FilterS:\nF#_1^1{6}*V_6^1{-5}3\n"
        "Option:\nYukawa\nQED\n"
        "Loops:\n2\nOrder:\n4\n"
        "Propagators:\nV_1^1{1}*V_2^1{1}\n2*i*e^0*I{1^-2}*K2^-1{1}*d_{1}{12}\n"
        "Vertexes:\n1/2*i*e*T^1_2^3*F#_1^2{6}*V_1^1{-3}*F_1_3{-2}\n";
    EXPECT_EQ(Serializer::to_string(TheoryParser(theory_with_raw_filter).parse()), theory_with_raw_filter);
}

} // namespace
