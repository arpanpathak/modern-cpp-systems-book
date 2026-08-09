// ─────────────────────────────────────────────────────────────────────────────
// unique_ptr_usage.cpp - Chapter 4: the unique_ptr contract, line by line.
//
// Build: clang++ -std=c++20 unique_ptr_usage.cpp -o unique_ptr_usage
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>
#include <memory>      // std::unique_ptr, std::make_unique

struct Order
{
    int id = 0;
    double price = 0.0;
};

// Ownership transfer by value: the function TAKES ownership.
void consume(std::unique_ptr<Order> order)
{
    std::printf("consuming order %d\n", order->id);
    // order is destroyed here; the heap Order is freed automatically.
}

int main()
{
    // make_unique: allocate + construct in ONE step (exception-safe, and
    // never leaks if the constructor throws).
    auto order = std::make_unique<Order>(Order{42, 100.0});

    // `order` is move-only:
    //   auto copy = order;            // COMPILE ERROR: deleted copy ctor
    //   auto copy = std::make_unique<Order>(*order);  // explicit deep copy

    consume(std::move(order));         // transfer ownership, leave `order`
                                       // as a valid-but-empty unique_ptr

    // order is now nullptr. Using it would be a logic error (well-defined,
    // but wrong) - the type enforced single ownership for us.
    std::printf("order is %s\n", order ? "alive" : "null");
    return 0;
}
