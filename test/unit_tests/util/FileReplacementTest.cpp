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

#include <fstream>
#include <iterator>
#include <string>

#include <gtest/gtest.h>

#include "util/FileReplacement.h"
#include "util/PathUtil.h"

class FileReplacementTest: public ::testing::Test {
protected:
    void SetUp() override {
        folder = Util::getTmpDirSubfolder("file-replacement-test");
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    void TearDown() override { fs::remove_all(folder); }

    static void put(const fs::path& file, const std::string& text) { std::ofstream(file) << text; }
    static std::string get(const fs::path& file) {
        std::ifstream in(file);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    auto count() const { return std::distance(fs::directory_iterator(folder), fs::directory_iterator()); }

    fs::path folder;
};

TEST_F(FileReplacementTest, ReplacesAllFiles) {
    const auto a = folder / "a", b = folder / "b";
    put(a, "old a");
    fs::permissions(a, fs::perms::owner_read | fs::perms::owner_write);
    FileReplacement files;
    put(files.add(b), "new b");
    put(files.add(a), "new a");
    EXPECT_EQ(get(a), "old a");
    EXPECT_FALSE(fs::exists(b));
    files.commit();
    EXPECT_EQ(get(a), "new a");
    EXPECT_EQ(get(b), "new b");
    EXPECT_EQ(fs::status(a).permissions(), fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_EQ(count(), 2);
}

TEST_F(FileReplacementTest, WithoutCommitNothingHappens) {
    const auto a = folder / "a";
    put(a, "old");
    {
        FileReplacement files;
        put(files.add(a), "new");
    }
    EXPECT_EQ(get(a), "old");
    EXPECT_EQ(count(), 1);
}

TEST_F(FileReplacementTest, AFailureInBetweenBringsAllBack) {
    const auto a = folder / "a", b = folder / "b", c = folder / "c";
    put(a, "old a");
    FileReplacement files;
    put(files.add(a), "new a");
    put(files.add(b), "new b");
    const auto written = files.add(c);
    put(written, "new c");
    fs::create_directory(c);  // appears before the last step
    put(c / "content", "x");
    EXPECT_THROW(files.commit(), fs::filesystem_error);
    EXPECT_EQ(get(a), "old a");
    EXPECT_FALSE(fs::exists(b));
    EXPECT_TRUE(fs::is_directory(c));
    EXPECT_EQ(count(), 2);
}

TEST_F(FileReplacementTest, LeavesFilesWithSimilarNamesAlone) {
    const auto a = folder / "a";
    put(a, "old");
    put(folder / "a.new~", "mine");
    put(folder / "a.old~", "mine too");
    FileReplacement files;
    put(files.add(a), "new");
    put(files.add(folder / "last"), "new");
    files.commit();
    EXPECT_EQ(get(a), "new");
    EXPECT_EQ(get(folder / "a.new~"), "mine");
    EXPECT_EQ(get(folder / "a.old~"), "mine too");
    EXPECT_EQ(count(), 4);
}

TEST_F(FileReplacementTest, KeepsTheOldFileIfAsked) {
    const auto a = folder / "a", b = folder / "b";
    put(a, "old");
    FileReplacement files;
    put(files.add(a, /*keepOld=*/true), "new");
    put(files.add(b), "note");
    files.commit();
    EXPECT_EQ(get(a), "new");
    EXPECT_EQ(get(folder / "a.old~"), "old");
    ASSERT_EQ(files.getKept().size(), 1);
    EXPECT_EQ(files.getKept()[0], folder / "a.old~");
    // The same content is not worth keeping
    put(files.add(a, /*keepOld=*/true), "new");
    put(files.add(b), "note");
    files.commit();
    EXPECT_FALSE(fs::exists(folder / "a.old~2"));
}

TEST_F(FileReplacementTest, KeepsAFileThatCannotBeRead) {
    const auto a = folder / "a", b = folder / "b";
    put(a, "secret");
    fs::permissions(a, fs::perms::owner_write);
    FileReplacement files;
    put(files.add(a, /*keepOld=*/true), "new");
    put(files.add(b), "note");
    files.commit();
    ASSERT_EQ(files.getKept().size(), 1);
    fs::permissions(files.getKept()[0], fs::perms::owner_all);
    EXPECT_EQ(get(files.getKept()[0]), "secret");
}

TEST_F(FileReplacementTest, KeepsWhatIsSetAside) {
    const auto a = folder / "a", b = folder / "b";
    put(a, "of another note");
    FileReplacement files;
    files.setAside(a);
    put(files.add(b), "new");
    files.commit();
    EXPECT_FALSE(fs::exists(a));
    EXPECT_EQ(get(folder / "a.old~"), "of another note");
}

#ifndef _WIN32
TEST_F(FileReplacementTest, LinksToAFileGetTheirOwnContent) {
    const auto file = folder / "file", link = folder / "link", other = folder / "other";
    put(file, "same");
    put(other, "other");
    fs::create_symlink("file", link);
    FileReplacement::releaseLinks(link);
    EXPECT_TRUE(fs::is_symlink(link)) << "nothing leads to this one";
    FileReplacement::releaseLinks(file);
    EXPECT_FALSE(fs::is_symlink(link));
    fs::remove(file);
    EXPECT_EQ(get(link), "same");
    EXPECT_EQ(get(other), "other");
}

TEST_F(FileReplacementTest, ReplacesLinksAndRespectsProtection) {
    const auto real = folder / "real", link = folder / "link";
    put(real, "old");
    fs::create_symlink(real, link);
    FileReplacement files;
    put(files.add(link), "new");
    files.commit();
    EXPECT_FALSE(fs::is_symlink(link));
    EXPECT_EQ(get(link), "new");
    EXPECT_EQ(get(real), "old");
    fs::create_symlink(folder / "nowhere", folder / "open");
    EXPECT_EQ(Util::resolveLinks(folder / "open"), folder / "nowhere");

    fs::permissions(real, fs::perms::owner_read);
    if (!std::ofstream(real, std::ios::app)) {  // root may write anyway
        EXPECT_THROW(files.add(real), fs::filesystem_error);
    }
    fs::permissions(real, fs::perms::owner_all);
}
#endif
