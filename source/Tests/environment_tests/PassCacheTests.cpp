/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * -------------------------------------------------------
 * PassCacheTests.cpp
 * -------------------------------------------------------
 * Created: 14/12/2026
 * -------------------------------------------------------
 */
#include <catch2/catch_all.hpp>
#include <SceneryEditorX/utils/pass_cache.h>
#include <cstddef>
#include <cstdint>
#include <memory>

using SceneryEditorX::Utils::PassCache;

namespace
{
	/** @brief A value that counts its live objects, to see how many entries a cache keeps. */
	struct Counted
	{
		static inline int s_Live = 0;

		explicit Counted(const int number) : value(number) { ++s_Live; }
		Counted(const Counted &other) : value(other.value) { ++s_Live; }
		Counted &operator=(const Counted &) = default;
		~Counted() { --s_Live; }

		int value;
	};
}

TEST_CASE("Pass cache: a pass finds the values it stored", "[environment][pass-cache]")
{
	PassCache<int> cache;
	CHECK(cache.Find(0) == nullptr);
	CHECK(cache.Find(1000) == nullptr);

	cache.Begin();
	cache.Store(3, 30);
	cache.Store(0, 1);
	REQUIRE(cache.Find(3) != nullptr);
	CHECK(*cache.Find(3) == 30);
	REQUIRE(cache.Find(0) != nullptr);
	CHECK(*cache.Find(0) == 1);

	// Slots the pass never wrote are zeroed, and pass 0 never runs
	CHECK(cache.Find(1) == nullptr);
	CHECK(cache.Find(2) == nullptr);
	CHECK(cache.Find(4) == nullptr);
	CHECK(cache.Find(size_t{1} << 20) == nullptr);

	// Storing a key again replaces its value
	cache.Store(3, 31);
	REQUIRE(cache.Find(3) != nullptr);
	CHECK(*cache.Find(3) == 31);
	CHECK(*cache.Find(0) == 1);

	// A key far past the others grows the slots
	cache.Store(5000, 7);
	REQUIRE(cache.Find(5000) != nullptr);
	CHECK(*cache.Find(5000) == 7);
	CHECK(cache.Find(4999) == nullptr);
	CHECK(*cache.Find(3) == 31);

	// The second value takes the first one's place: the first is let go at once, not at the next pass
	PassCache<std::shared_ptr<int>> held;
	const auto first = std::make_shared<int>(1);
	const auto second = std::make_shared<int>(2);
	held.Begin();
	held.Store(3, first);
	held.Store(3, second);
	CHECK(first.use_count() == 1);
	CHECK(second.use_count() == 2);
	REQUIRE(held.Find(3) != nullptr);
	CHECK(**held.Find(3) == 2);

	// In place: a key stored a hundred times in one pass keeps one entry, not one per store
	REQUIRE(Counted::s_Live == 0);
	{
		PassCache<Counted> counted;
		counted.Begin();
		for (int store = 0; store < 100; ++store)
			counted.Store(7, Counted{store});
		CHECK(Counted::s_Live == 1);
		REQUIRE(counted.Find(7) != nullptr);
		CHECK(counted.Find(7)->value == 99);
	}
	CHECK(Counted::s_Live == 0);
}

TEST_CASE("Pass cache: a new pass forgets the last one's values", "[environment][pass-cache]")
{
	PassCache<int> cache;
	cache.Begin();
	cache.Store(2, 20);
	cache.Store(6, 60);

	cache.Begin();
	CHECK(cache.Find(2) == nullptr);
	CHECK(cache.Find(6) == nullptr);

	cache.Store(2, 21);
	REQUIRE(cache.Find(2) != nullptr);
	CHECK(*cache.Find(2) == 21);
	CHECK(cache.Find(6) == nullptr);

	cache.Begin();
	cache.Begin();
	CHECK(cache.Find(2) == nullptr);

	// And lets them go: no copy of an earlier pass's values stays behind
	PassCache<std::shared_ptr<int>> held;
	const auto value = std::make_shared<int>(5);
	held.Begin();
	held.Store(1, value);
	CHECK(value.use_count() == 2);
	held.Begin();
	CHECK(value.use_count() == 1);
}

TEST_CASE("Pass cache: the pass number wrapping matches no older slot", "[environment][pass-cache]")
{
	// An 8-bit counter wraps after 255 passes; the editor's 32-bit one after about 4 billion
	PassCache<int, uint8_t> cache;
	cache.Store(4, 40);	// Pass 1
	cache.Store(9, 90);
	REQUIRE(cache.Find(4) != nullptr);
	CHECK(*cache.Find(4) == 40);
	CHECK(cache.Find(5) == nullptr);	// A slot no pass wrote: zeroed, and pass 0 never runs

	for (int pass = 2; pass <= 255; ++pass)
		cache.Begin();
	cache.Store(9, 91);	// Pass 255
	CHECK(cache.Find(4) == nullptr);
	REQUIRE(cache.Find(9) != nullptr);
	CHECK(*cache.Find(9) == 91);

	// The counter wraps to pass 1 again: slot 4, written in the first pass 1, must not match it
	cache.Begin();
	CHECK(cache.Find(4) == nullptr);
	CHECK(cache.Find(9) == nullptr);

	cache.Store(4, 41);
	REQUIRE(cache.Find(4) != nullptr);
	CHECK(*cache.Find(4) == 41);
	CHECK(cache.Find(0) == nullptr);	// Unwritten slots still match nothing after the wrap
	CHECK(cache.Find(5) == nullptr);

	// And once more around: 255 passes later it is pass 1 again
	for (int pass = 0; pass < 255; ++pass)
		cache.Begin();
	CHECK(cache.Find(4) == nullptr);
	cache.Store(9, 92);
	REQUIRE(cache.Find(9) != nullptr);
	CHECK(*cache.Find(9) == 92);
}
