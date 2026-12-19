// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/background/zelium/startup_boost_autostart_linux.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/environment.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/cstring_view.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/common/auto_start_linux.h"
#include "chrome/common/chrome_paths.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/grit/branded_strings.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/l10n/l10n_util.h"

namespace zelium::startup_boost {

namespace {

// Set by the development build's launcher to its own path.
constexpr char kLauncherEnvVar[] = "ZELIUM_LAUNCHER";
// Set by Helium's wrapper scripts, as by Chromium's.
constexpr char kWrapperEnvVar[] = "CHROME_WRAPPER";

// GNOME waits this many seconds after login before it starts the entry, so
// the desktop comes up first. Other desktops ignore the key.
constexpr int kAutostartDelaySeconds = 15;

// The entries are written and removed in the order of the calls, off the UI
// thread, and a change made just before exit still lands.
scoped_refptr<base::SequencedTaskRunner> GetTaskRunner() {
  static base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>> runner(
      base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN}));
  return *runner;
}

std::optional<std::string> GetNonEmptyEnvVar(base::Environment& environment,
                                             base::cstring_view name) {
  std::optional<std::string> value = environment.GetVar(name);
  if (!value || value->empty()) {
    return std::nullopt;
  }
  return value;
}

// One argument for the Exec key (Desktop Entry Specification, "The Exec
// key"): a literal % is %%, and an argument with a reserved character goes in
// double quotes, inside which ", `, $ and \ take a backslash.
std::string QuoteArgForExec(const std::string& arg) {
  std::string escaped;
  base::ReplaceChars(arg, "%", "%%", &escaped);
  if (escaped.find_first_of(" \t\n\"'\\><~|&;$*?#()`") == std::string::npos) {
    return escaped;
  }
  std::string quoted = "\"";
  for (char c : escaped) {
    if (c == '"' || c == '`' || c == '$' || c == '\\') {
      quoted += '\\';
    }
    quoted += c;
  }
  quoted += '"';
  return quoted;
}

// A value of the string type: the Exec key is one too, so the backslashes of
// its quoting are escaped once more, as the specification asks.
std::string EscapeStringValue(const std::string& value) {
  std::string escaped;
  for (char c : value) {
    switch (c) {
      case '\\':
        escaped += "\\\\";
        break;
      case '\n':
        escaped += "\\n";
        break;
      case '\t':
        escaped += "\\t";
        break;
      case '\r':
        escaped += "\\r";
        break;
      default:
        escaped += c;
    }
  }
  return escaped;
}

void WriteEntry(const std::string& file_name, const std::string& contents) {
  std::unique_ptr<base::Environment> environment = base::Environment::Create();
  const base::FilePath directory =
      AutoStart::GetAutostartDirectory(environment.get());
  const base::FilePath path = directory.Append(file_name);
  std::string current;
  if (base::ReadFileToString(path, &current) && current == contents) {
    return;
  }
  if (!base::CreateDirectory(directory) ||
      !base::ImportantFileWriter::WriteFileAtomically(path, contents)) {
    LOG(WARNING) << "Startup boost: could not write " << path;
  }
}

void RemoveEntry(const std::string& file_name) {
  if (!AutoStart::Remove(file_name)) {
    LOG(WARNING) << "Startup boost: could not remove the autostart entry "
                 << file_name;
  }
}

}  // namespace

std::string GetAutostartFileName(const base::FilePath& user_data_dir) {
  return base::StringPrintf("zelium-startup-boost-%08x.desktop",
                            base::PersistentHash(user_data_dir.value()));
}

base::CommandLine GetAutostartCommandLine(const base::FilePath& user_data_dir) {
  std::unique_ptr<base::Environment> environment = base::Environment::Create();
  base::FilePath program;
  if (std::optional<std::string> launcher =
          GetNonEmptyEnvVar(*environment, kLauncherEnvVar)) {
    program = base::FilePath(*launcher);
  } else if (std::optional<std::string> wrapper =
                 GetNonEmptyEnvVar(*environment, kWrapperEnvVar)) {
    program = base::FilePath(*wrapper);
  } else {
    base::PathService::Get(base::FILE_EXE, &program);
  }
  base::CommandLine command(program);
  // Only when this process was given one: an explicit --user-data-dir also
  // changes the window's class, which would part its windows from the
  // desktop entry's icon. A launcher or wrapper that passes one of its own
  // puts the arguments it is given after it, and the last --user-data-dir
  // wins, so the entry starts this directory and not the launcher's.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          ::switches::kUserDataDir)) {
    command.AppendSwitchPath(::switches::kUserDataDir, user_data_dir);
  }
  command.AppendSwitch(::switches::kNoStartupWindow);
  return command;
}

std::string GetAutostartFileContents(const base::CommandLine& command,
                                     const std::string& name,
                                     const std::string& comment) {
  std::string exec;
  for (const std::string& arg : command.argv()) {
    if (!exec.empty()) {
      exec += ' ';
    }
    exec += QuoteArgForExec(arg);
  }

  std::string contents =
      "[Desktop Entry]\n"
      "Type=Application\n"
      "Name=" +
      EscapeStringValue(name) +
      "\n"
      "Comment=" +
      EscapeStringValue(comment) +
      "\n"
      "Exec=" +
      EscapeStringValue(exec) + "\n";
  // Desktops skip the entry once the program is gone, as when the
  // development build was unpacked somewhere else.
  if (command.GetProgram().IsAbsolute()) {
    contents +=
        "TryExec=" + EscapeStringValue(command.GetProgram().value()) + "\n";
  }
  contents += base::StringPrintf(
      "Terminal=false\n"
      "X-GNOME-Autostart-enabled=true\n"
      "X-GNOME-Autostart-Delay=%d\n",
      kAutostartDelaySeconds);
  return contents;
}

void SetLaunchAtLogin(bool enabled) {
  base::FilePath user_data_dir;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data_dir)) {
    return;
  }
  std::string file_name = GetAutostartFileName(user_data_dir);
  if (!enabled) {
    GetTaskRunner()->PostTask(
        FROM_HERE, base::BindOnce(&RemoveEntry, std::move(file_name)));
    return;
  }
  std::string contents = GetAutostartFileContents(
      GetAutostartCommandLine(user_data_dir),
      l10n_util::GetStringUTF8(IDS_PRODUCT_NAME),
      l10n_util::GetStringUTF8(IDS_ZELIUM_STARTUP_BOOST_AUTOSTART_COMMENT));
  GetTaskRunner()->PostTask(FROM_HERE,
                            base::BindOnce(&WriteEntry, std::move(file_name),
                                           std::move(contents)));
}

}  // namespace zelium::startup_boost
