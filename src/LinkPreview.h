// The card a web link shows: what the page says about itself. It is read from the start of the page, and only public addresses are read.
#pragma once

#include <cstddef>
#include <string>

// What a page says about itself, each as plain text: its title, description, picture and site name. Empty when the page says nothing.
struct LinkCard {
    std::string title;
    std::string description;
    std::string image;
    std::string site;
};

// Bytes of a page read for its card: the tags sit at the top of a page.
constexpr std::size_t kLinkPreviewBytes = 256 * 1024;

// The card from a page's HTML: the Open Graph or Twitter tags, with the <title> as the fallback for the title. A picture must be a public
// http or https address.
LinkCard parseLinkCard(const std::string& html);

// True for an http or https link to a public address. Localhost, private and loopback addresses, and local names are refused.
bool isPublicHttpUrl(const std::string& url);
