// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

// Known issues in path.hpp:
// - Copy assignment uses std::copy without resize (undefined behavior)

#include <vector>

#include <gtest/gtest.h>
#include <lui/graphics/path.hpp>

using namespace lui::graphics;

TEST (Path, default_constructor) {
    Path p;
    EXPECT_TRUE (p.data().empty());
}

TEST (Path, move_to) {
    Path p;
    p.move_to (10.f, 20.f);

    EXPECT_FALSE (p.data().empty());
    auto it = p.begin();
    EXPECT_EQ ((*it).type, PathOp::MOVE);
    EXPECT_FLOAT_EQ ((*it).x1, 10.f);
    EXPECT_FLOAT_EQ ((*it).y1, 20.f);
}

TEST (Path, line_to) {
    Path p;
    p.move_to (10.f, 20.f);
    p.line_to (30.f, 40.f);

    auto it = p.begin();
    EXPECT_EQ ((*it).type, PathOp::MOVE);

    ++it;
    EXPECT_EQ ((*it).type, PathOp::LINE);
    EXPECT_FLOAT_EQ ((*it).x1, 30.f);
    EXPECT_FLOAT_EQ ((*it).y1, 40.f);
}

TEST (Path, line_to_empty_path_adds_move) {
    Path p;
    p.line_to (30.f, 40.f);

    auto it = p.begin();
    EXPECT_EQ ((*it).type, PathOp::MOVE);
    EXPECT_FLOAT_EQ ((*it).x1, 0.f);
    EXPECT_FLOAT_EQ ((*it).y1, 0.f);
}

TEST (Path, quad_to) {
    Path p;
    p.move_to (10.f, 20.f);
    p.quad_to (30.f, 40.f, 50.f, 60.f);

    auto it = p.begin();
    ++it;
    EXPECT_EQ ((*it).type, PathOp::QUADRATIC);
    EXPECT_FLOAT_EQ ((*it).x1, 30.f);
    EXPECT_FLOAT_EQ ((*it).y1, 40.f);
    EXPECT_FLOAT_EQ ((*it).x2, 50.f);
    EXPECT_FLOAT_EQ ((*it).y2, 60.f);
}

TEST (Path, cubic_to) {
    Path p;
    p.move_to (10.f, 20.f);
    p.cubic_to (30.f, 40.f, 50.f, 60.f, 70.f, 80.f);

    auto it = p.begin();
    ++it;
    EXPECT_EQ ((*it).type, PathOp::CUBIC);
    EXPECT_FLOAT_EQ ((*it).x1, 30.f);
    EXPECT_FLOAT_EQ ((*it).y1, 40.f);
    EXPECT_FLOAT_EQ ((*it).x2, 50.f);
    EXPECT_FLOAT_EQ ((*it).y2, 60.f);
    EXPECT_FLOAT_EQ ((*it).x3, 70.f);
    EXPECT_FLOAT_EQ ((*it).y3, 80.f);
}

TEST (Path, close_path) {
    Path p;
    p.move_to (10.f, 20.f);
    p.line_to (30.f, 40.f);
    p.close_path();

    auto it = p.begin();
    ++it;
    ++it;
    EXPECT_EQ ((*it).type, PathOp::CLOSE);
}

TEST (Path, range_based_for) {
    Path p;
    p.move_to (0.f, 0.f);
    p.line_to (10.f, 10.f);
    p.close_path();

    int count = 0;
    for (const auto& item : p) {
        count++;
        EXPECT_TRUE (item.type == PathOp::MOVE || item.type == PathOp::LINE || item.type == PathOp::CLOSE);
    }
    EXPECT_EQ (count, 3);
}

TEST (Path, iterating_gives_each_item_in_order) {
    Path p;
    p.move_to (1.f, 2.f);
    p.line_to (3.f, 4.f);
    p.quad_to (5.f, 6.f, 7.f, 8.f);
    p.cubic_to (9.f, 10.f, 11.f, 12.f, 13.f, 14.f);
    p.close_path();

    std::vector<PathItem> items;
    for (const auto& item : p)
        items.push_back (item);
    ASSERT_EQ (items.size(), 5u);
    EXPECT_EQ (items[0].type, PathOp::MOVE);
    EXPECT_EQ (items[0].x1, 1.f);
    EXPECT_EQ (items[0].y1, 2.f);
    EXPECT_EQ (items[1].type, PathOp::LINE);
    EXPECT_EQ (items[1].x1, 3.f);
    EXPECT_EQ (items[1].y1, 4.f);
    EXPECT_EQ (items[2].type, PathOp::QUADRATIC);
    EXPECT_EQ (items[2].x2, 7.f);
    EXPECT_EQ (items[2].y2, 8.f);
    EXPECT_EQ (items[3].type, PathOp::CUBIC);
    EXPECT_EQ (items[3].x1, 9.f);
    EXPECT_EQ (items[3].y3, 14.f);
    EXPECT_EQ (items[4].type, PathOp::CLOSE);

    // An empty path has nothing to give
    Path empty;
    EXPECT_TRUE (empty.begin() == empty.end());
}

TEST (Path, clear) {
    Path p;
    p.move_to (10.f, 20.f);
    EXPECT_FALSE (p.data().empty());

    p.clear();
    EXPECT_TRUE (p.data().empty());
}

TEST (Path, begin_path) {
    Path p;
    p.move_to (10.f, 20.f);
    p.begin_path();
    EXPECT_TRUE (p.data().empty());
}

TEST (Path, reserve) {
    Path p;
    auto initial_size = p.data().size();
    p.reserve (100);
    EXPECT_GE (p.data().capacity(), initial_size + 100);
}

TEST (Path, add_ellipse) {
    Path p;
    p.add_ellipse (10.f, 20.f, 100.f, 50.f);

    int move_count  = 0;
    int cubic_count = 0;

    for (const auto& item : p) {
        if (item.type == PathOp::MOVE)
            move_count++;
        if (item.type == PathOp::CUBIC)
            cubic_count++;
    }

    EXPECT_GT (move_count, 0);
    EXPECT_EQ (cubic_count, 4);
}

TEST (Path, add_ellipse_rectangle) {
    Path p;
    Rectangle<float> r (10.f, 20.f, 100.f, 50.f);
    p.add_ellipse (r);

    int count = 0;
    for ([[maybe_unused]] const auto& item : p)
        ++count;
    EXPECT_GT (count, 0);
}

TEST (PathOp, enum_values) {
    EXPECT_EQ (static_cast<int> (PathOp::MOVE), 100000);
    EXPECT_EQ (static_cast<int> (PathOp::LINE), 100001);
    EXPECT_EQ (static_cast<int> (PathOp::QUADRATIC), 100002);
    EXPECT_EQ (static_cast<int> (PathOp::CUBIC), 100003);
    EXPECT_EQ (static_cast<int> (PathOp::CLOSE), 100004);
}

TEST (PathItem, default_values) {
    PathItem item;
    EXPECT_EQ (item.type, PathOp::MOVE);
    EXPECT_FLOAT_EQ (item.x1, 0.f);
    EXPECT_FLOAT_EQ (item.y1, 0.f);
    EXPECT_FLOAT_EQ (item.x2, 0.f);
    EXPECT_FLOAT_EQ (item.y2, 0.f);
    EXPECT_FLOAT_EQ (item.x3, 0.f);
    EXPECT_FLOAT_EQ (item.y3, 0.f);
}

TEST (Graphics, rounded_rect_all_corners) {
    Path p;
    rounded_rect (p, 0.f, 0.f, 100.f, 100.f, 10.f, 10.f, true, true, true, true);

    bool has_cubic = false;

    for (const auto& item : p) {
        if (item.type == PathOp::CUBIC)
            has_cubic = true;
    }

    EXPECT_TRUE (has_cubic);
}

TEST (Graphics, rounded_rect_no_corners) {
    Path p;
    rounded_rect (p, 0.f, 0.f, 100.f, 100.f, 10.f, 10.f, false, false, false, false);

    bool has_cubic = false;

    for (const auto& item : p) {
        if (item.type == PathOp::CUBIC)
            has_cubic = true;
    }

    EXPECT_FALSE (has_cubic);
}

TEST (Graphics, rounded_rect_simple) {
    Path p;
    rounded_rect (p, 10.f, 20.f, 100.f, 50.f, 5.f);

    int cubic_count = 0;
    for (const auto& item : p) {
        if (item.type == PathOp::CUBIC)
            cubic_count++;
    }

    EXPECT_EQ (cubic_count, 4);
}
