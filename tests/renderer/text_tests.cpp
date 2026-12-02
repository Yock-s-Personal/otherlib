/**
 * \file tests/renderer/text_tests.cpp
 *
 * text with no GPU: a font made into its table and its texture, the stamp that tells a
 * baked font from a stale one, a baked font written and read back, the settings beside a
 * font, a font read from what was kept of it and made only when nothing fresh is, and a
 * string laid out into lines
 **/
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>

#include "file/path_helpers.hpp"

#include "other_test.hpp"
#include "text/font.hpp"
#include "text/font_maker.hpp"
#include "text/font_source.hpp"
#include "text/text_layout.hpp"

namespace other {

  class text_tests : public other_test {
   protected:
    void SetUp() override {
      other_test::SetUp();
      const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
      sandbox = std::filesystem::temp_directory_path() / "other-text-tests" / info->name();
      std::filesystem::remove_all(sandbox);
      std::filesystem::create_directories(sandbox);
    }

    void TearDown() override {
      other_test::TearDown();
      std::error_code ec;
      std::filesystem::remove_all(sandbox, ec);
    }

    /// the engine's own font, which is the one font the repository has
    static filepath engine_font() {
      return resolve_asset_path(kEngineGameFont).resolved;
    }

    /// few characters and small, so that making it is quick in a debug build too
    static font_settings quick_settings() {
      font_settings settings;
      settings.glyph_size = 24;
      settings.ranges.push_back({ 0x30, 0x5A });
      settings.ranges.push_back({ 0x20, 0x20 });
      return settings;
    }

    void write(const filepath& file, const std::string_view text) const {
      std::filesystem::create_directories(file.parent_path());
      std::ofstream out(file, std::ios::binary | std::ios::trunc);
      ASSERT_TRUE(out.is_open()) << file.string();
      out.write(text.data(), static_cast<std::streamsize>(text.size()));
    }

    /// the engine's font copied into the sandbox, with the quick settings beside it
    filepath font_in_sandbox(const std::string_view name = "hud.ttf") const {
      const filepath file = sandbox / "fonts" / name;
      std::filesystem::create_directories(file.parent_path());
      std::filesystem::copy_file(engine_font(), file, std::filesystem::copy_options::overwrite_existing);
      filepath settings = file;
      settings += kFontSettingsSuffix;
      write(settings, "schema-version = 1\n\n[font]\nsize = 24\nranges = [ [ 48, 90 ], [ 32, 32 ] ]\n");
      return file;
    }

    /// a font nobody made: every glyph half an em wide and one high from the baseline
    static font_table plain_table() {
      font_table table;
      table.glyph_size = 32;
      table.distance_range = 4.f;
      table.line_height = 1.2f;
      table.ascender = 1.f;
      table.descender = -0.2f;
      for (const uint32_t character : { uint32_t{ ' ' }, uint32_t{ '?' }, uint32_t{ 'A' }, uint32_t{ 'B' }, uint32_t{ 0xE9 } }) {
        font_glyph glyph{ .character = character, .advance = 0.5f };
        if (character != ' ') {
          glyph.plane = { 0.f, 0.f, 0.5f, 1.f };
          glyph.uv = { 0.1f, 0.2f, 0.3f, 0.4f };
        }
        table.glyphs.push_back(glyph);
      }
      table.pairs.push_back({ .first = 'A', .second = 'B', .advance = -0.1f });
      return table;
    }

    static ostd::vector<placed_glyph> lay_out(const std::string_view text, const text_block& block, text_extent* extent = nullptr, const font_table& table = plain_table()) {
      ostd::vector<placed_glyph> glyphs;
      const text_extent measured = lay_out_text(table, text, block, glyphs);
      if (extent != nullptr) {
        *extent = measured;
      }
      return glyphs;
    }

    /// a rectangle 100 wide and 50 high with an em of 10
    static text_block block(text_align align = text_align::LEFT, text_vertical_align vertical = text_vertical_align::TOP, bool wrap = true, float width = 100.f) {
      return { .area_min = { 0.f, 0.f }, .area_max = { width, 50.f }, .size = 10.f, .align = align, .vertical = vertical, .wrap = wrap };
    }

    filepath sandbox;
  };

  TEST_F(text_tests, a_font_is_made_into_a_table_and_a_texture) {
    const ostd::vector<uint8_t> bytes = read_font_bytes(engine_font());
    ASSERT_FALSE(bytes.empty()) << engine_font().string();
    const font_settings settings = quick_settings();
    const font_data made = make_font(bytes, settings, 4);
    ASSERT_TRUE(made.valid());

    /// '0' to 'Z' and the space
    EXPECT_EQ(made.table.glyphs.size(), 44u);
    EXPECT_TRUE(std::ranges::is_sorted(made.table.glyphs, {}, &font_glyph::character));
    EXPECT_EQ(made.width, made.height);
    EXPECT_EQ(made.width % 4, 0u);
    EXPECT_EQ(made.pixels.size(), size_t{ made.width } * made.height * 4);
    EXPECT_EQ(made.table.glyph_size, 24u);
    EXPECT_GT(made.table.distance_range, 0.f);
    EXPECT_GT(made.table.line_height, 1.f);
    EXPECT_GT(made.table.ascender, 0.f);
    EXPECT_LT(made.table.descender, 0.f);
    EXPECT_EQ(made.stamp, font_stamp(bytes, settings));

    const font_glyph* letter = made.table.find('H');
    ASSERT_NE(letter, nullptr);
    /// taller than wide, standing on the baseline, and somewhere inside the texture with
    ///  its top above its bottom
    EXPECT_GT(letter->plane.z, letter->plane.x);
    EXPECT_GT(letter->plane.w - letter->plane.y, letter->plane.z - letter->plane.x);
    EXPECT_NEAR(letter->plane.y, 0.f, 0.15f);
    EXPECT_GE(letter->uv.x, 0.f);
    EXPECT_LE(letter->uv.z, 1.f);
    EXPECT_LT(letter->uv.x, letter->uv.z);
    EXPECT_LT(letter->uv.y, letter->uv.w);

    /// the engine's font is of one width: every advance is the same, and a space has
    ///  one and nothing to draw
    const font_glyph* space = made.table.find(' ');
    ASSERT_NE(space, nullptr);
    EXPECT_FLOAT_EQ(space->advance, letter->advance);
    EXPECT_EQ(space->plane, glm::vec4(0.f));
    EXPECT_EQ(made.table.find('a'), nullptr);

    /// the middle of an 'H' is on its bar, inside it, and the corner of its quad is
    ///  outside: the fourth channel is the plain distance, over half inside and under
    ///  half outside
    const auto distance_at = [&made](float u, float v) -> uint8_t {
      const uint32_t x = std::min(static_cast<uint32_t>(u * static_cast<float>(made.width)), made.width - 1);
      const uint32_t y = std::min(static_cast<uint32_t>(v * static_cast<float>(made.height)), made.height - 1);
      return made.pixels[(size_t{ y } * made.width + x) * 4 + 3];
    };
    EXPECT_GT(distance_at((letter->uv.x + letter->uv.z) * 0.5f, (letter->uv.y + letter->uv.w) * 0.5f), 128);
    EXPECT_LT(distance_at(letter->uv.x, letter->uv.y), 96);
  }

  TEST_F(text_tests, the_same_font_and_settings_are_made_the_same_however_many_threads_make_them) {
    const ostd::vector<uint8_t> bytes = read_font_bytes(engine_font());
    ASSERT_FALSE(bytes.empty());
    const font_data one = make_font(bytes, quick_settings(), 1);
    const font_data four = make_font(bytes, quick_settings(), 4);
    ASSERT_TRUE(one.valid());
    ASSERT_TRUE(four.valid());
    EXPECT_EQ(one.width, four.width);
    EXPECT_EQ(one.pixels, four.pixels);
    EXPECT_EQ(one.stamp, four.stamp);
  }

  TEST_F(text_tests, bytes_that_are_no_font_and_a_font_with_none_of_the_characters_make_nothing) {
    const std::string_view text = "this is not a font file, however long it goes on for";
    const std::span<const uint8_t> not_a_font{ reinterpret_cast<const uint8_t*>(text.data()), text.size() };
    EXPECT_FALSE(make_font(not_a_font, quick_settings(), 1).valid());
    EXPECT_FALSE(make_font({}, quick_settings(), 1).valid());
  }

  TEST_F(text_tests, a_stamp_is_of_the_bytes_and_of_every_setting) {
    const ostd::vector<uint8_t> bytes = read_font_bytes(engine_font());
    ASSERT_FALSE(bytes.empty());
    const font_settings settings = quick_settings();
    const uint64_t stamp = font_stamp(bytes, settings);
    EXPECT_EQ(stamp, font_stamp(bytes, quick_settings()));

    font_settings larger = settings;
    larger.glyph_size = 32;
    EXPECT_NE(font_stamp(bytes, larger), stamp);

    font_settings more = settings;
    more.ranges.push_back({ 0x61, 0x7A });
    EXPECT_NE(font_stamp(bytes, more), stamp);

    font_settings heavier = settings;
    heavier.axes.push_back({ .tag = { 'w', 'g', 'h', 't' }, .value = 700.f });
    EXPECT_NE(font_stamp(bytes, heavier), stamp);

    ostd::vector<uint8_t> other_bytes = bytes;
    other_bytes.back() ^= 0x01;
    EXPECT_NE(font_stamp(other_bytes, settings), stamp);

    /// no ranges is the ranges a font has when none are given, and not no characters
    font_settings none;
    font_settings said = none;
    said.ranges.assign(font_ranges(none).begin(), font_ranges(none).end());
    EXPECT_EQ(font_ranges(none).size(), 2u);
    EXPECT_EQ(font_stamp(bytes, none), font_stamp(bytes, said));
  }

  TEST_F(text_tests, a_baked_font_is_read_back_as_it_was_written) {
    font_data data;
    data.table = plain_table();
    data.width = 8;
    data.height = 4;
    data.stamp = 0x1234'5678'9ABC'DEF0ull;
    for (size_t at = 0; at < size_t{ data.width } * data.height * 4; ++at) {
      data.pixels.push_back(static_cast<uint8_t>(at * 7));
    }
    ASSERT_TRUE(data.valid());

    const filepath file = sandbox / "deep" / "folder" / "plain.ofont";
    ASSERT_TRUE(write_baked_font(data, file));
    EXPECT_FALSE(std::filesystem::exists(file.string() + ".part"));

    EXPECT_EQ(read_baked_font_stamp(file), opt<uint64_t>{ data.stamp });
    const opt<font_data> read = read_baked_font(file);
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->width, 8u);
    EXPECT_EQ(read->height, 4u);
    EXPECT_EQ(read->stamp, data.stamp);
    EXPECT_EQ(read->pixels, data.pixels);
    EXPECT_EQ(read->table.glyph_size, 32u);
    EXPECT_FLOAT_EQ(read->table.distance_range, 4.f);
    EXPECT_FLOAT_EQ(read->table.line_height, 1.2f);
    EXPECT_FLOAT_EQ(read->table.ascender, 1.f);
    EXPECT_FLOAT_EQ(read->table.descender, -0.2f);
    ASSERT_EQ(read->table.glyphs.size(), data.table.glyphs.size());
    const font_glyph* letter = read->table.find('A');
    ASSERT_NE(letter, nullptr);
    EXPECT_FLOAT_EQ(letter->advance, 0.5f);
    EXPECT_EQ(letter->plane, glm::vec4(0.f, 0.f, 0.5f, 1.f));
    EXPECT_EQ(letter->uv, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));
    EXPECT_FLOAT_EQ(read->table.pair_spacing('A', 'B'), -0.1f);
    EXPECT_FLOAT_EQ(read->table.pair_spacing('B', 'A'), 0.f);

    /// a font that was not made is not written
    EXPECT_FALSE(write_baked_font({}, sandbox / "nothing.ofont"));
    EXPECT_FALSE(std::filesystem::exists(sandbox / "nothing.ofont"));
  }

  TEST_F(text_tests, a_baked_font_that_is_cut_short_or_of_another_version_is_not_read) {
    font_data data;
    data.table = plain_table();
    data.width = 4;
    data.height = 4;
    data.pixels.assign(64, 200);
    const filepath file = sandbox / "plain.ofont";
    ASSERT_TRUE(write_baked_font(data, file));
    ASSERT_TRUE(read_baked_font(file).has_value());

    std::string bytes;
    {
      std::ifstream in(file, std::ios::binary);
      bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    /// its last pixels gone
    write(sandbox / "short.ofont", std::string_view{ bytes }.substr(0, bytes.size() - 10));
    EXPECT_FALSE(read_baked_font(sandbox / "short.ofont").has_value());
    /// more after its end than it says it has
    write(sandbox / "long.ofont", bytes + "more");
    EXPECT_FALSE(read_baked_font(sandbox / "long.ofont").has_value());
    /// the version after this one, which is the four bytes after the four that name it
    std::string newer = bytes;
    newer[4] = static_cast<char>(kBakedFontFormatVersion + 1);
    write(sandbox / "newer.ofont", newer);
    EXPECT_FALSE(read_baked_font(sandbox / "newer.ofont").has_value());
    EXPECT_FALSE(read_baked_font_stamp(sandbox / "newer.ofont").has_value());
    /// not a baked font at all, and not there
    write(sandbox / "other.ofont", "a file of something else that is long enough to hold a head of a baked font");
    EXPECT_FALSE(read_baked_font(sandbox / "other.ofont").has_value());
    EXPECT_FALSE(read_baked_font(sandbox / "missing.ofont").has_value());
    EXPECT_FALSE(read_baked_font_stamp(sandbox / "missing.ofont").has_value());
  }

  TEST_F(text_tests, the_settings_beside_a_font_are_read_and_what_is_wrong_in_them_is_said) {
    const filepath font_file = sandbox / "hud.ttf";
    ostd::vector<std::string> warnings;

    /// none beside it: the defaults, and nothing to say
    const font_settings defaults = read_font_settings(font_file, warnings);
    EXPECT_EQ(defaults.glyph_size, 48u);
    EXPECT_TRUE(defaults.ranges.empty());
    EXPECT_TRUE(defaults.axes.empty());
    EXPECT_TRUE(warnings.empty());

    write(sandbox / "hud.ttf.odecl.toml", "schema-version = 1\n\n[font]\nsize = 64\nranges = [ [ 32, 126 ], [ 0x400, 0x4FF ] ]\n\n[font.axes]\nwght = 700\nwdth = 87.5\n");
    const font_settings read = read_font_settings(font_file, warnings);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(read.glyph_size, 64u);
    ASSERT_EQ(read.ranges.size(), 2u);
    EXPECT_EQ(read.ranges[0], (character_range{ 32, 126 }));
    EXPECT_EQ(read.ranges[1], (character_range{ 0x400, 0x4FF }));
    ASSERT_EQ(read.axes.size(), 2u);
    const auto weight = std::ranges::find(read.axes, std::array<char, 4>{ 'w', 'g', 'h', 't' }, &font_axis::tag);
    ASSERT_NE(weight, read.axes.end());
    EXPECT_FLOAT_EQ(weight->value, 700.f);

    /// a size no font is made at, a range the wrong way round, an axis with no number
    write(sandbox / "hud.ttf.odecl.toml", "[font]\nsize = 4000\nranges = [ [ 90, 65 ], [ 65, 90 ], 12 ]\n\n[font.axes]\nweight = 700\nwght = \"bold\"\n");
    const font_settings partly = read_font_settings(font_file, warnings);
    EXPECT_EQ(partly.glyph_size, 48u);
    ASSERT_EQ(partly.ranges.size(), 1u);
    EXPECT_EQ(partly.ranges[0], (character_range{ 65, 90 }));
    EXPECT_TRUE(partly.axes.empty());
    EXPECT_EQ(warnings.size(), 5u);

    warnings.clear();
    write(sandbox / "hud.ttf.odecl.toml", "this is = not [ toml");
    EXPECT_EQ(read_font_settings(font_file, warnings), font_settings{});
    EXPECT_EQ(warnings.size(), 1u);

    warnings.clear();
    write(sandbox / "hud.ttf.odecl.toml", "[audio]\nvolume = 1.0\n");
    EXPECT_EQ(read_font_settings(font_file, warnings), font_settings{});
    EXPECT_EQ(warnings.size(), 1u);
  }

  TEST_F(text_tests, a_font_is_made_once_and_then_read_from_what_was_kept_of_it) {
    const filepath font_file = font_in_sandbox();
    const filepath kept_folder = sandbox / ".other" / "fonts";

    const loaded_font first = load_font_file(font_file, kept_folder);
    ASSERT_EQ(first.from, loaded_font::source::MADE) << first.problem;
    EXPECT_TRUE(first.warnings.empty());
    EXPECT_EQ(first.data.table.glyphs.size(), 44u);
    const filepath kept = kept_font_file(kept_folder, font_file);
    ASSERT_TRUE(std::filesystem::is_regular_file(kept)) << kept.string();
    EXPECT_EQ(kept.extension(), kBakedFontExtension);

    const loaded_font second = load_font_file(font_file, kept_folder);
    ASSERT_EQ(second.from, loaded_font::source::KEPT);
    EXPECT_EQ(second.data.stamp, first.data.stamp);
    EXPECT_EQ(second.data.pixels, first.data.pixels);
    EXPECT_EQ(second.data.table.glyphs.size(), first.data.table.glyphs.size());

    /// other settings: what was kept is of another font now, and is made again and replaced
    write(sandbox / "fonts" / "hud.ttf.odecl.toml", "[font]\nsize = 24\nranges = [ [ 48, 57 ] ]\n");
    const loaded_font third = load_font_file(font_file, kept_folder);
    ASSERT_EQ(third.from, loaded_font::source::MADE);
    EXPECT_EQ(third.data.table.glyphs.size(), 10u);
    EXPECT_NE(third.data.stamp, first.data.stamp);
    EXPECT_EQ(read_baked_font_stamp(kept), opt<uint64_t>{ third.data.stamp });
    EXPECT_EQ(load_font_file(font_file, kept_folder).from, loaded_font::source::KEPT);

    /// a font of the same name in another folder is another kept file
    EXPECT_NE(kept_font_file(kept_folder, sandbox / "elsewhere" / "hud.ttf"), kept);
  }

  TEST_F(text_tests, a_baked_font_beside_a_font_is_read_before_anything_is_made_and_a_stale_one_is_passed_over) {
    const filepath font_file = font_in_sandbox();
    const loaded_font made = load_font_file(font_file, {});
    ASSERT_EQ(made.from, loaded_font::source::MADE) << made.problem;
    /// with nowhere to keep it, nothing was written
    EXPECT_FALSE(std::filesystem::exists(sandbox / ".other"));

    const filepath beside = baked_font_beside(font_file);
    EXPECT_EQ(beside.filename().string(), "hud.ttf.ofont");
    ASSERT_TRUE(write_baked_font(made.data, beside));
    const loaded_font read = load_font_file(font_file, {});
    ASSERT_EQ(read.from, loaded_font::source::BAKED);
    EXPECT_EQ(read.data.pixels, made.data.pixels);

    /// a baked font named by itself is read as it is, with no font file asked for
    std::filesystem::copy_file(beside, sandbox / "alone.ofont");
    const loaded_font alone = load_font_file(sandbox / "alone.ofont", {});
    ASSERT_EQ(alone.from, loaded_font::source::BAKED);
    EXPECT_EQ(alone.data.stamp, made.data.stamp);

    /// the one beside the font is of other settings now
    write(sandbox / "fonts" / "hud.ttf.odecl.toml", "[font]\nsize = 24\nranges = [ [ 48, 57 ] ]\n");
    const loaded_font again = load_font_file(font_file, {});
    ASSERT_EQ(again.from, loaded_font::source::MADE);
    EXPECT_EQ(again.data.table.glyphs.size(), 10u);
  }

  TEST_F(text_tests, a_file_that_is_no_font_says_why_nothing_came_of_it) {
    write(sandbox / "broken.ttf", "not a font");
    const loaded_font broken = load_font_file(sandbox / "broken.ttf", sandbox / "kept");
    EXPECT_EQ(broken.from, loaded_font::source::NONE);
    EXPECT_FALSE(broken.data.valid());
    EXPECT_NE(broken.problem.find("broken.ttf"), std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(sandbox / "kept"));

    const loaded_font missing = load_font_file(sandbox / "missing.ttf", {});
    EXPECT_EQ(missing.from, loaded_font::source::NONE);
    EXPECT_NE(missing.problem.find("missing.ttf"), std::string::npos);

    write(sandbox / "broken.ofont", "not a baked font");
    const loaded_font baked = load_font_file(sandbox / "broken.ofont", {});
    EXPECT_EQ(baked.from, loaded_font::source::NONE);
    EXPECT_NE(baked.problem.find("broken.ofont"), std::string::npos);
  }

  TEST_F(text_tests, a_line_is_laid_out_left_to_right_from_the_top_of_its_rectangle_with_the_fonts_spacing) {
    text_extent extent;
    const ostd::vector<placed_glyph> glyphs = lay_out("AB", block(), &extent);
    ASSERT_EQ(glyphs.size(), 2u);
    /// the top of the line is the top of the rectangle, and its baseline an ascender under
    EXPECT_EQ(glyphs[0].plane, glm::vec4(0.f, 40.f, 5.f, 50.f));
    /// half an em on, less the tenth that an A and a B are closer by
    EXPECT_EQ(glyphs[1].plane, glm::vec4(4.f, 40.f, 9.f, 50.f));
    EXPECT_EQ(glyphs[0].uv, glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));
    EXPECT_EQ(extent.lines, 1u);
    EXPECT_FLOAT_EQ(extent.width, 9.f);
    EXPECT_FLOAT_EQ(extent.height, 12.f);

    /// the other way round they are not closer
    const ostd::vector<placed_glyph> turned = lay_out("BA", block());
    ASSERT_EQ(turned.size(), 2u);
    EXPECT_FLOAT_EQ(turned[1].plane.x, 5.f);

    /// a space moves the pen and draws nothing
    const ostd::vector<placed_glyph> spaced = lay_out("A A", block());
    ASSERT_EQ(spaced.size(), 2u);
    EXPECT_FLOAT_EQ(spaced[1].plane.x, 10.f);
  }

  TEST_F(text_tests, a_line_is_put_at_the_left_the_middle_or_the_right_and_the_lines_at_the_top_the_middle_or_the_bottom) {
    /// two glyphs with nothing between them are 10 wide
    EXPECT_FLOAT_EQ(lay_out("AA", block(text_align::LEFT))[0].plane.x, 0.f);
    EXPECT_FLOAT_EQ(lay_out("AA", block(text_align::CENTER))[0].plane.x, 45.f);
    EXPECT_FLOAT_EQ(lay_out("AA", block(text_align::RIGHT))[0].plane.x, 90.f);
    /// spaces at the end of a line are not part of what is centred
    EXPECT_FLOAT_EQ(lay_out("AA   ", block(text_align::CENTER))[0].plane.x, 45.f);

    /// a line is 12 high, an ascender of 10 and a descender of 2, in a rectangle of 50
    EXPECT_FLOAT_EQ(lay_out("A", block(text_align::LEFT, text_vertical_align::TOP))[0].plane.w, 50.f);
    EXPECT_FLOAT_EQ(lay_out("A", block(text_align::LEFT, text_vertical_align::MIDDLE))[0].plane.w, 31.f);
    EXPECT_FLOAT_EQ(lay_out("A", block(text_align::LEFT, text_vertical_align::BOTTOM))[0].plane.w, 12.f);
    /// two lines are 24: a line height of 12 between their baselines
    const ostd::vector<placed_glyph> two = lay_out("A\nA", block(text_align::LEFT, text_vertical_align::BOTTOM));
    ASSERT_EQ(two.size(), 2u);
    EXPECT_FLOAT_EQ(two[0].plane.w, 24.f);
    EXPECT_FLOAT_EQ(two[1].plane.w, 12.f);
  }

  TEST_F(text_tests, a_line_too_long_is_broken_at_its_last_space_and_a_word_too_long_is_not_broken) {
    /// each word is 10 wide and a space 5: two words and their space are 25, in 22
    text_extent extent;
    const ostd::vector<placed_glyph> wrapped = lay_out("AA AA AA", block(text_align::LEFT, text_vertical_align::TOP, true, 22.f), &extent);
    ASSERT_EQ(wrapped.size(), 6u);
    EXPECT_EQ(extent.lines, 3u);
    EXPECT_FLOAT_EQ(extent.width, 10.f);
    for (size_t line = 0; line < 3; ++line) {
      EXPECT_FLOAT_EQ(wrapped[line * 2].plane.x, 0.f) << line;
      EXPECT_FLOAT_EQ(wrapped[line * 2 + 1].plane.x, 5.f) << line;
      EXPECT_FLOAT_EQ(wrapped[line * 2].plane.w, 50.f - 12.f * static_cast<float>(line)) << line;
    }

    /// in 26 two words fit a line
    lay_out("AA AA AA", block(text_align::LEFT, text_vertical_align::TOP, true, 26.f), &extent);
    EXPECT_EQ(extent.lines, 2u);
    EXPECT_FLOAT_EQ(extent.width, 25.f);

    /// not asked to wrap, it is one line that runs out of the rectangle
    const ostd::vector<placed_glyph> long_line = lay_out("AA AA AA", block(text_align::LEFT, text_vertical_align::TOP, false, 22.f), &extent);
    EXPECT_EQ(extent.lines, 1u);
    EXPECT_FLOAT_EQ(long_line.back().plane.z, 40.f);

    /// one word of 30 in 22 is not broken, and what follows it is on the next line
    const ostd::vector<placed_glyph> word = lay_out("AAAAAA AA", block(text_align::LEFT, text_vertical_align::TOP, true, 22.f), &extent);
    ASSERT_EQ(word.size(), 8u);
    EXPECT_EQ(extent.lines, 2u);
    EXPECT_FLOAT_EQ(word[5].plane.z, 30.f);
    EXPECT_FLOAT_EQ(word[6].plane.x, 0.f);
  }

  TEST_F(text_tests, a_new_line_in_the_string_is_a_new_line_and_a_character_the_font_has_not_is_its_question_mark) {
    text_extent extent;
    const ostd::vector<placed_glyph> lines = lay_out("A\r\nB\n\nA", block(), &extent);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(extent.lines, 4u);
    EXPECT_FLOAT_EQ(lines[1].plane.w, 38.f);
    /// the empty line between is a line all the same
    EXPECT_FLOAT_EQ(lines[2].plane.w, 14.f);
    /// no pair spacing across the end of a line
    EXPECT_FLOAT_EQ(lines[1].plane.x, 0.f);

    /// 'Z' is not in the font, an e with an acute is, as two bytes of UTF-8; a byte that
    ///  is no character is the question mark too
    const ostd::vector<placed_glyph> mixed = lay_out("Z\xC3\xA9\xFF", block());
    ASSERT_EQ(mixed.size(), 3u);
    EXPECT_FLOAT_EQ(mixed[2].plane.x, 10.f);

    /// with no question mark either, what the font has not is passed over
    font_table bare = plain_table();
    std::erase_if(bare.glyphs, [](const font_glyph& glyph) -> bool { return glyph.character == '?'; });
    EXPECT_EQ(lay_out("ZAZ", block(), nullptr, bare).size(), 1u);
  }

  TEST_F(text_tests, nothing_is_laid_out_of_no_string_no_size_or_no_font) {
    text_extent extent;
    EXPECT_TRUE(lay_out("", block(), &extent).empty());
    EXPECT_EQ(extent.lines, 0u);

    text_block flat = block();
    flat.size = 0.f;
    EXPECT_TRUE(lay_out("AB", flat).empty());
    EXPECT_TRUE(lay_out("AB", block(), nullptr, font_table{}).empty());
    /// only spaces: a line, and nothing to draw
    EXPECT_TRUE(lay_out("   ", block(), &extent).empty());
    EXPECT_EQ(extent.lines, 1u);
  }

}  // namespace other
