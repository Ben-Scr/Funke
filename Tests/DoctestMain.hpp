#pragma once

// The forced PCH supplies the interface. Only the two runners' Main.cpp files include the implementation.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>
#include <iostream>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
	// Keep test diagnostics (including engine logs and child processes) out of stdout XML.
	// doctest holds a reference to its options, so this base must outlive the reporter.
	struct XmlOutput {
		doctest::ContextOptions options;
		std::ostringstream report;
		int saved = -1;

		explicit XmlOutput(const doctest::ContextOptions& source) : options(source) {
			if (source.cout != &std::cout)
				return;

			std::cout.flush();
			std::fflush(stdout);
#ifdef _WIN32
			saved = _dup(_fileno(stdout));
			if (saved < 0 || _dup2(_fileno(stderr), _fileno(stdout)) < 0)
#else
			saved = dup(STDOUT_FILENO);
			if (saved < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
#endif
				throw std::runtime_error("Cannot redirect diagnostics for doctest XML");
			options.cout = &report;
		}

		~XmlOutput() {
			if (saved < 0)
				return;

			std::cout.flush();
			std::fflush(stdout);
#ifdef _WIN32
			_dup2(saved, _fileno(stdout));
			_close(saved);
#else
			dup2(saved, STDOUT_FILENO);
			close(saved);
#endif
			std::cout << report.view() << std::flush;
		}
	};

	struct NativeXmlReporter final : private XmlOutput, doctest::XmlReporter {
		explicit NativeXmlReporter(const doctest::ContextOptions& source)
			: XmlOutput(source), doctest::XmlReporter(options) {}

		unsigned executed = 0;

		void test_case_start(const doctest::TestCaseData& data) override {
			++executed;
			XmlReporter::test_case_start(data);
		}

		void test_run_end(const doctest::TestRunStats& stats) override {
			// doctest 2.5 counts filter matches before applying --first and --last.
			auto totals = stats;
			totals.numTestCasesPassingFilters = executed;
			XmlReporter::test_run_end(totals);
		}
	};
}

int main(int argc, char** argv) {
	// registerReporter inserts only. Replace the built-in factory to keep --reporters=xml working.
	doctest::detail::getReporters().at({ 0, "xml" }) = doctest::detail::reporterCreator<NativeXmlReporter>;
	return doctest::Context(argc, argv).run();
}
