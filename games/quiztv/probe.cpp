#include "game_catalog.h"
#include <QCoreApplication>
#include <cstdio>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using namespace prepare;
    try {
        const auto args = app.arguments();
        require(args.size() == 3, "Usage: QuizTvProbe EBOOT.elf NEW_OUTPUT_DIRECTORY");
        generateDesktopSources(args[1], args[2]);
        return 0;
    } catch (const std::exception &error) {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
