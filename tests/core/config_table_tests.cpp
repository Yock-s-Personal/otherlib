/**
 * \file tests/core/config_table_tests.cpp
 **/
#include "core/config_table_tests.hpp"

namespace other {

  TEST_F(config_table_tests, load_from_file) {
    const std::string test_config =
      R"(
    [section1]
    key1 = "value1"
    [section2]
    key2 = 42
    key4 = true
    [section3]
    key3 = [1, 2, 3]
  )";

    config_table cfg = config_table::load_from_source(test_config);
    ASSERT_TRUE(cfg.valid);
    ASSERT_TRUE(cfg.has_path("section1.key1"));

    EXPECT_EQ(cfg.get_value<std::string>("section1.key1", "incorrect"), "value1");
    EXPECT_EQ(cfg.get_value<int>("section2.key2", 0), 42);
    EXPECT_EQ(cfg.get_value<bool>("section2.key4", false), true);

    auto key3 = cfg.get_value<ostd::vector<int>>("section3.key3", {});
    EXPECT_EQ(key3.size(), 3);
    EXPECT_EQ(key3[0], 1);
    EXPECT_EQ(key3[1], 2);
    EXPECT_EQ(key3[2], 3);
  }

  /// a setting that is a real number is often written with no point: it is that number,
  ///  and not the default with a warning
  TEST_F(config_table_tests, a_whole_number_is_read_where_a_real_is_asked_for) {
    const config_table cfg = config_table::load_from_source("[rendering]\ndetail-error = 0\nscale = 2\nexact = 0.25\n");
    ASSERT_TRUE(cfg.valid);
    EXPECT_EQ(cfg.get_value<float>("rendering.detail-error", 0.002f), 0.f);
    EXPECT_EQ(cfg.get_value<double>("rendering.scale", 1.0), 2.0);
    EXPECT_EQ(cfg.get_value<float>("rendering.exact", 1.f), 0.25f);
    /// and a real is still not a whole number
    EXPECT_EQ(cfg.get_value<int>("rendering.exact", 7), 7);
  }

}  // namespace other