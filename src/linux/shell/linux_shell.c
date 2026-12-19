// Copyright (c) Epic Games Tools
// Licensed under the MIT license (https://opensource.org/license/mit/)

////////////////////////////////
//~ rjf: Generated Code

#include "generated/linux_shell.meta.c"

////////////////////////////////
//~ rjf: @per_os_impl Shell Operations

// Runs a program from PATH with an argument vector, without a shell, so that
// messages, titles, paths and URLs never reach /bin/sh as code. Writes
// `stdin_data` to the program's standard input, and reads its standard output
// into `out` (NUL-terminated) when `out` is given. Returns 1 if the program
// started; `*exit_code` is its exit status, or -1.
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>
#include <sys/wait.h>
extern char **environ;

internal B32
lnx_sh_run(char **argv, String8 stdin_data, char *out, U64 out_size, int *exit_code)
{
  int in_pipe[2] = {-1, -1};
  int out_pipe[2] = {-1, -1};
  B32 started = 0;
  if(exit_code != 0) { *exit_code = -1; }
  if(pipe2(in_pipe, O_CLOEXEC) != 0) { return 0; }
  if(out != 0 && pipe2(out_pipe, O_CLOEXEC) != 0) { close(in_pipe[0]); close(in_pipe[1]); return 0; }
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, in_pipe[0], STDIN_FILENO);
  if(out != 0) { posix_spawn_file_actions_adddup2(&actions, out_pipe[1], STDOUT_FILENO); }
  pid_t pid = 0;
  started = (posix_spawnp(&pid, argv[0], &actions, 0, argv, environ) == 0);
  posix_spawn_file_actions_destroy(&actions);
  close(in_pipe[0]);
  if(out != 0) { close(out_pipe[1]); }
  if(started)
  {
    for(U64 off = 0; off < stdin_data.size;)
    {
      ssize_t n = write(in_pipe[1], stdin_data.str + off, stdin_data.size - off);
      if(n <= 0) { break; }
      off += (U64)n;
    }
  }
  close(in_pipe[1]);
  if(out != 0)
  {
    U64 used = 0;
    if(started)
    {
      for(;;)
      {
        ssize_t n = read(out_pipe[0], out + used, out_size - 1 - used);
        if(n <= 0) { break; }
        used += (U64)n;
        if(used >= out_size - 1) { break; }
      }
    }
    out[used] = 0;
    close(out_pipe[0]);
  }
  if(started)
  {
    int status = 0;
    while(waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if(exit_code != 0 && WIFEXITED(status)) { *exit_code = WEXITSTATUS(status); }
  }
  return started;
}

internal void
sh_message(B32 error, String8 title, String8 message)
{
  B32 done = 0;
  B32 text_is_long = (str8_find_needle(message, 0, s("\n"), 0) < message.size);
  
  //- rjf: try zenity
  if(!done)
  {
    Temp scratch = scratch_begin(0, 0);
    char *title_c = (char *)str8f(scratch.arena, "--title=%S", title).str;
    int exit_code = -1;
    if(text_is_long)
    {
      char *argv[] = {"zenity", "--text-info", "--no-markup", title_c, 0};
      done = lnx_sh_run(argv, message, 0, 0, &exit_code) && exit_code != 127;
    }
    else
    {
      char *text_c = (char *)str8f(scratch.arena, "--text=%S", message).str;
      char *argv[] = {"zenity", error ? "--error" : "--info", "--no-markup", title_c, text_c, 0};
      done = lnx_sh_run(argv, str8_zero(), 0, 0, &exit_code) && exit_code != 127;
    }
    scratch_end(scratch);
  }
  
  //- rjf: fall back to stderr
  if(!done)
  {
    if(error)
    {
      fprintf(stderr, "[X] ");
    }
    fprintf(stderr, "%.*s\n", str8_varg(title));
    fprintf(stderr, "%.*s\n\n", str8_varg(message));
  }
}

internal String8
sh_pick_file(Arena *arena, String8 title, String8 initial_path)
{
  String8 result = {0};
  B32 done = 0;
  
  //- rjf: try zenity
  if(!done)
  {
    Temp scratch = scratch_begin(&arena, 1);
    char *argv[] =
    {
      "zenity", "--file-selection",
      (char *)str8f(scratch.arena, "--filename=%S", initial_path).str,
      (char *)str8f(scratch.arena, "--title=%S", title).str,
      0,
    };
    U64 output_buffer_size = 4096;
    char *output_buffer = push_array(scratch.arena, char, output_buffer_size);
    int exit_code = -1;
    done = lnx_sh_run(argv, str8_zero(), output_buffer, output_buffer_size, &exit_code) && exit_code != 127;
    if(done && exit_code == 0)
    {
      String8 path = str8_cstring_capped(output_buffer, output_buffer+output_buffer_size);
      if(path.size > 0 && path.str[path.size-1] == '\n')
      {
        path = str8_chop(path, 1);
      }
      result = str8_copy(arena, path);
    }
    scratch_end(scratch);
  }
  
  return result;
}

internal void
sh_show_in_file_browser(String8 path)
{
  B32 done = 0;
  
  //- rjf: try xdg-open
  if(!done)
  {
    Temp scratch = scratch_begin(0, 0);
    char *argv[] = {"xdg-open", (char *)str8f(scratch.arena, "%S", str8_chop_last_slash(path)).str, 0};
    int exit_code = -1;
    done = lnx_sh_run(argv, str8_zero(), 0, 0, &exit_code) && exit_code == 0;
    scratch_end(scratch);
  }
  
  //- rjf: fallback -> tell user
  if(!done)
  {
    Temp scratch = scratch_begin(0, 0);
    sh_message(1, s("Error"), s("Could not find a way to show the file using the locally installed system utilities."));
    scratch_end(scratch);
  }
}

internal void
sh_open_in_browser(String8 url)
{
  B32 done = 0;
  
  //- rjf: try xdg-open
  if(!done)
  {
    Temp scratch = scratch_begin(0, 0);
    char *argv[] = {"xdg-open", (char *)str8f(scratch.arena, "%S", url).str, 0};
    int exit_code = -1;
    done = lnx_sh_run(argv, str8_zero(), 0, 0, &exit_code) && exit_code == 0;
    scratch_end(scratch);
  }
  
  //- rjf: fallback -> tell user
  if(!done)
  {
    Temp scratch = scratch_begin(0, 0);
    sh_message(1, s("Error"), str8f(scratch.arena, "Could not find a way to open %S in a locally installed browser.", url));
    scratch_end(scratch);
  }
}

internal B32
sh_install_or_uninstall_self(B32 write, B32 install)
{
  B32 install_state = 0;
  Temp scratch = scratch_begin(0, 0);
  
  //- rjf: unpack context
  char *home = getenv("HOME");
  
  //- rjf: get local user binary path
  String8 bin_path = str8f(scratch.arena, "%s/.local/bin", home);
  String8 symlink_path = str8f(scratch.arena, "%S/raddbg", bin_path);
  
  //- rjf: get xdg local application install info path
  String8 application_name = str8_chop_last_dot(str8_skip_last_slash(get_process_info()->binary_file_path));
  char *xdg_data_home_cstring = getenv("XDG_DATA_HOME");
  String8 desktop_entries_folder_name = str8_cstring(xdg_data_home_cstring);
  if(desktop_entries_folder_name.size == 0)
  {
    desktop_entries_folder_name = str8f(scratch.arena, "%s/.local/share", home);
  }
  String8 desktop_file_path = str8f(scratch.arena, "%S/applications/%S.desktop", desktop_entries_folder_name, application_name);
  
  //- rjf: get icon image path
  B32 has_icon = 0;
  String8 icon_path = {0};
#if LNX_WM_ICON
  {
    has_icon = 1;
    icon_path = str8f(scratch.arena, "%S/%S.png", get_process_info()->user_program_config_data_path, application_name);
  }
#endif
  
  //- rjf: if writing -> do mutation
  if(write)
  {
    //- rjf: install -> write info
    if(install)
    {
      //- rjf: write icon
      write_data_to_file_path(icon_path, lnx_sh_logo_file_bytes);
      
      //- rjf: write .desktop file
      String8 desktop_file_data = str8f(scratch.arena,
                                        "[Desktop Entry]\n"
                                        "Type=Application\n"
                                        "Version=" BUILD_VERSION_STRING_LITERAL "\n"
                                        "Name=" BUILD_TITLE "\n"
                                        "Comment=" BUILD_TITLE_STRING_LITERAL "\n"
                                        "Exec=%S\n"
                                        "%s%S%s" // (optional icon)
                                        "Terminal=%s\n"
                                        "Categories=Utility;Development;",
                                        get_process_info()->binary_file_path,
                                        has_icon ? "Icon=" : "",
                                        has_icon ? icon_path : s(""),
                                        has_icon ? "\n" : "",
                                        BUILD_CONSOLE_INTERFACE ? "true" : "false");
      write_data_to_file_path(desktop_file_path, desktop_file_data);
      
      //- rjf: make symlink in binary path to this exe
      make_directory(str8_chop_last_slash(symlink_path));
      LNX_RETRY_ON_EINTR(symlink((char *)get_process_info()->binary_file_path.str, (char *)symlink_path.str));
    }
    
    //- rjf: uninstall -> delete files
    else
    {
      delete_file_at_path(icon_path);
      delete_file_at_path(desktop_file_path);
      unlink((char *)symlink_path.str);
    }
    
    install_state = install;
  }
  
  //- rjf: do reading -> check if installation state exists
  else
  {
    install_state = file_path_exists(desktop_file_path);
  }
  
  scratch_end(scratch);
  return install_state;
}
