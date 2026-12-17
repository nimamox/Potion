#pragma once
#include <string>
namespace potion {
// Only Notion-hosted uploaded HTML is eligible, never an arbitrary web embed.
std::string html_embed_block_id(const std::string &source);
bool notion_html_file_url(const std::string &url);
std::string html_embed_document(const std::string &html, const std::string &block_id);
std::string html_embed_response_headers();
}
