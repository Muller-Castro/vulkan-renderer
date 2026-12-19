#include "app/application.hpp"
#include "util/cli.hpp"
#include "util/log.hpp"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    CliOptions options;
    std::string error;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            std::fputs(cliUsage().c_str(), stdout);
            return 0;
        }
    }
    if (!tryParseArguments(argc, argv, options, error)) {
        util::error("{}", error);
        std::fputs(cliUsage().c_str(), stderr);
        return 2;
    }

    Application app(options);
    return app.run();
}
