#include "core/App.h"
#include "core/CommandLine.h"

int main(int argc, char** argv)
{
	CommandLine commandLine;
	commandLine.Parse(argc, argv);

	App app;
	return app.Run(commandLine);
}
