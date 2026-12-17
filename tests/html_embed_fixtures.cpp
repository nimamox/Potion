// Host-only bridge for exercising the exact isolated-document bootstrap.
#include "potion/html_embed.hpp"
#include "potion/json.hpp"
#include <iostream>
#include <iterator>
int main() {
  const std::string input{std::istreambuf_iterator<char>(std::cin), {}};
  const auto fixture = potion::Json::parse(input);
  std::cout << potion::html_embed_document(fixture.get("html").string(),
                                          fixture.get("id").string());
}
