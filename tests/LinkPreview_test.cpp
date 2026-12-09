// Checks for the link card: what a page's tags give, and which addresses are read.
#include <cstdio>
#include <string>

#include "LinkPreview.h"

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::fprintf(stderr, "FAILED: %s\n", what);
    }
}

}  // namespace

int main() {
    // Open Graph tags are used, with the entities in them decoded and white space tidied.
    const LinkCard og = parseLinkCard(R"(<html><head><title>Plain title</title>
        <meta property="og:title" content="Tom &amp; Jerry&#39;s   Show">
        <meta content="A  show &quot;about&quot;
          cats" property="og:description">
        <meta property='og:image' content='https://example.com/pic.png'>
        <meta property="og:site_name" content="Example">
        </head></html>)");
    expect(og.title == "Tom & Jerry's Show", "the Open Graph title is used, decoded and tidied");
    expect(og.description == "A show \"about\" cats", "the description is read whatever the attribute order");
    expect(og.image == "https://example.com/pic.png", "a picture with single quotes is read");
    expect(og.site == "Example", "the site name is read");

    // Twitter tags fill in, and the <title> is the last resort.
    const LinkCard twitter = parseLinkCard(R"(<meta name="twitter:title" content="From Twitter"><meta name="description" content="Plain description">)");
    expect(twitter.title == "From Twitter", "a Twitter title is used when there is no Open Graph one");
    expect(twitter.description == "Plain description", "the plain description is the last choice");
    const LinkCard titled = parseLinkCard("<title>  Only a title\n</title>");
    expect(titled.title == "Only a title", "the page title is the fallback, tidied");

    // A picture must be a public web address. A relative or private one is dropped.
    expect(parseLinkCard(R"(<meta property="og:image" content="/relative.png">)").image.empty(), "a relative picture is dropped");
    expect(parseLinkCard(R"(<meta property="og:image" content="http://192.168.1.5/x.png">)").image.empty(), "a private picture is dropped");

    // Long fields are cut, and never in the middle of a character.
    // The title is cut to 300 bytes. Here that leaves the 299 letters, since the accented letter after them doesn't fit whole.
    const LinkCard long_ = parseLinkCard("<meta property=\"og:title\" content=\"" + std::string(299, 'a') + "\xc3\xa9\xc3\xa9\">");
    expect(long_.title == std::string(299, 'a'), "a long title is cut to whole characters within its limit");

    // Pages with nothing useful give nothing.
    const LinkCard none = parseLinkCard("<html><body>just text</body></html>");
    expect(none.title.empty() && none.description.empty() && none.image.empty() && none.site.empty(), "a page with no tags gives an empty card");
    expect(parseLinkCard("").title.empty(), "an empty page gives an empty card");
    expect(parseLinkCard("<meta property=\"og:title\" content=\"unfinished").title.empty(), "an unfinished tag is ignored");

    // Only public http and https addresses are read.
    expect(isPublicHttpUrl("https://example.com/page?x=1"), "a public https address is read");
    expect(isPublicHttpUrl("http://news.example.org:8080/a"), "a public http address with a port is read");
    expect(isPublicHttpUrl("https://user:pw@example.com/"), "a user name in the address is allowed");
    expect(!isPublicHttpUrl("ftp://example.com/file"), "a non-web scheme is refused");
    expect(!isPublicHttpUrl("javascript:alert(1)"), "a script link is refused");
    expect(!isPublicHttpUrl("http://localhost:3000/"), "localhost is refused");
    expect(!isPublicHttpUrl("http://printer.local/"), "a local name is refused");
    expect(!isPublicHttpUrl("http://127.0.0.1/"), "loopback is refused");
    expect(!isPublicHttpUrl("http://10.1.2.3/"), "a 10.x private address is refused");
    expect(!isPublicHttpUrl("http://172.20.0.1/"), "a 172.16 private address is refused");
    expect(isPublicHttpUrl("http://172.40.0.1/"), "an address just outside 172.16/12 is read");
    expect(!isPublicHttpUrl("http://192.168.0.10/"), "a 192.168 address is refused");
    expect(!isPublicHttpUrl("http://169.254.169.254/latest"), "the link-local metadata address is refused");
    expect(!isPublicHttpUrl("http://[::1]/"), "IPv6 loopback is refused");
    expect(!isPublicHttpUrl("http://[fe80::1]/"), "IPv6 link-local is refused");
    expect(!isPublicHttpUrl("http://2130706433/"), "a number written as an address is refused");
    expect(!isPublicHttpUrl("https:///nohost"), "an address with no host is refused");

    if (failures == 0) {
        std::printf("link preview tests: all checks passed\n");
        return 0;
    }
    std::printf("link preview tests: %d failed\n", failures);
    return 1;
}
