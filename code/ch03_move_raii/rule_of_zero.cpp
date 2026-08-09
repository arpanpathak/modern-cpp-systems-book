// ─────────────────────────────────────────────────────────────────────────────
// rule_of_zero.cpp - Chapter 3: the modern default - let members do the work.
//
// Build: clang++ -std=c++20 rule_of_zero.cpp -o rule_of_zero
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <string>
#include <utility>    // std::move
#include <vector>

class OrderBook
{
    // The compiler-generated copy/move/destroy delegate to the members:
    //  - destroying an OrderBook destroys orders_ and symbols_ (vector and
    //    string free their buffers).
    //  - moving an OrderBook moves the vector's buffer pointer - O(1).
    //  - copying an OrderBook deep-copies the vector - correct by definition.
    // You wrote ZERO special members. This is the rule of zero.
public:
    OrderBook() = default;

    void add_order(int id, std::string symbol)
    {
        orders_.push_back(id);       // grows, reallocates, frees - all safe
        symbols_.push_back(std::move(symbol));
    }

    std::size_t size() const noexcept { return orders_.size(); }

private:
    std::vector<int> orders_;        // owns a heap buffer (RAII)
    std::vector<std::string> symbols_;
};

int main()
{
    OrderBook book;
    book.add_order(1, "NVDA");
    book.add_order(2, "AAPL");

    OrderBook copy = book;           // deep copy - correct, no extra code
    OrderBook moved = std::move(book);  // move - O(1), book left empty

    std::printf("copy size=%zu moved size=%zu original size=%zu\n",
                copy.size(), moved.size(), book.size());
    return 0;
}
