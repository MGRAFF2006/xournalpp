/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#include <bit>
#include <cstdint>
#include <random>
#include <string>

#include <glib.h>
#include <gtest/gtest.h>

#include "control/xojfile/XmlParserHelper.h"

using XmlParserHelper::parseShortDecimal;

TEST(XmlParserHelper, shortDecimalsAreCorrectlyRounded) {
    std::mt19937_64 random(1);
    for (int i = 0; i < 200000; ++i) {
        const size_t count = 1 + random() % 15;
        std::string s;
        for (size_t k = 0; k < count; ++k) {
            s += static_cast<char>('0' + random() % 10);
        }
        if (const size_t point = 1 + random() % count; random() % 8 != 0) {
            s.insert(point, ".");
        }
        if (random() % 2) {
            s.insert(0, "-");
        }
        const char* it = s.data();
        double value = 0;
        ASSERT_TRUE(parseShortDecimal(it, s.data() + s.size(), value)) << s;
        ASSERT_EQ(it, s.data() + s.size()) << s;
        // Compares the bits, as -0 == 0
        ASSERT_EQ(std::bit_cast<uint64_t>(value), std::bit_cast<uint64_t>(g_ascii_strtod(s.c_str(), nullptr))) << s;
    }
}

TEST(XmlParserHelper, shortDecimalsStopAtTheNextNumber) {
    const std::string s = "1.25 -3";
    const char* it = s.data();
    double value = 0;
    EXPECT_TRUE(parseShortDecimal(it, s.data() + s.size(), value));
    EXPECT_EQ(value, 1.25);
    EXPECT_EQ(it, s.data() + 4);
    // The end counts, not a terminating zero
    it = s.data();
    EXPECT_TRUE(parseShortDecimal(it, s.data() + 3, value));
    EXPECT_EQ(value, 1.2);
}

TEST(XmlParserHelper, otherFormsAreLeftToTheGeneralParser) {
    for (const std::string s: {"", "-", ".5", "-.5", "+1", " 1", "1e3", "1.5e-3", "1,5", "1.5x", "1.2.3", "nan", "inf",
                               "0x10", "1234567890123456", "0.1234567890123456", "123456789012345678901234567890"}) {
        const char* it = s.data();
        double value = 7;
        EXPECT_FALSE(parseShortDecimal(it, s.data() + s.size(), value)) << s;
        EXPECT_EQ(it, s.data()) << s;
        EXPECT_EQ(value, 7) << s;
    }
}
