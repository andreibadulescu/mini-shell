// SPDX-License-Identifier: BSD-3-Clause

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <fcntl.h>
#include <unistd.h>
#include <string.h>

#include "cmd.h"
#include "utils.h"

#define READ		0
#define WRITE		1

/**
 * Internal change-directory command.
 */
static bool shell_cd(word_t *dir)
{
	/* TODO: Execute cd. */

	if (dir && dir->next_word)
		return false;

	int rc;
	char *pwd = getenv("PWD");
	char *new_pwd = NULL;

	if (dir == NULL || !strcmp(dir->string, "~")) {
		new_pwd = getenv("HOME");

		if (new_pwd == NULL)
			return false;

		rc = chdir(new_pwd);

		if (rc < 0) {
			write(2, "no such file or directory\n", 27);
			return false;
		}

		setenv("OLDPWD", pwd, 1);
		setenv("PWD", new_pwd, 1);
		return true;
	}

	if (!strcmp(dir->string, "-")) {
		new_pwd = getenv("OLDPWD");

		if (new_pwd == NULL)
			return false;

		rc = chdir(new_pwd);

		if (rc < 0) {
			write(2, "no such file or directory\n", 27);
			return false;
		}

		write(1, new_pwd, strlen(new_pwd));
		write(1, "\n", 1);

		setenv("OLDPWD", pwd, 1);
		setenv("PWD", new_pwd, 1);
		return true;
	}

	rc = chdir(dir->string);
	if (rc < 0) {
		write(2, "no such file or directory\n", 27);
		return false;
	}

	setenv("OLDPWD", pwd, 1);

	char pwd_char[1024];

	getcwd(pwd_char, 1024);
	setenv("PWD", pwd_char, 1);
	return true;
}

static void shell_pwd(void)
{
	char *current_path = getenv("PWD");

	DIE(current_path == NULL, "pwd:getenv_pwd");
	write(1, current_path, strlen(current_path));
	write(1, "\n", 1);
}

/**
 * Internal exit/quit command.
 */
static int shell_exit(void)
{
	/* TODO: Execute exit/quit. */
	return SHELL_EXIT; /* TODO: Replace with actual exit code. */
}

static void retrieve_standard_fd(simple_command_t *s)
{
	dup2(20, 0);
	dup2(21, 1);
	dup2(22, 2);
	close(20);
	close(21);
	close(22);

	int *fd_ptr = (int *)s->aux;

	for (int i = 0; i < 3; i++)
		if (fd_ptr[i] < 1025)
			close(fd_ptr[i]);

	free(fd_ptr);
	s->aux = NULL;
}

static void redirect_fd(simple_command_t *s)
{
	dup2(0, 20);
	dup2(1, 21);
	dup2(2, 22);

	char *filename;
	int *fd_ptr = malloc(3 * sizeof(int));

	for (int i = 0; i < 3; i++)
		fd_ptr[i] = 1025;

	if (s->in != NULL) {
		if (!s->in->expand) {
			filename = get_word(s->in);
			fd_ptr[0] = open(filename, O_RDONLY, 0666);
			free(filename);
			dup2(fd_ptr[0], 0);
		} else {
			fd_ptr[0] = *(int *)(s->in->string);
			dup2(fd_ptr[0], 0);
			close(fd_ptr[0]);
		}
	}

	if (s->out != NULL && s->err != NULL && strcmp(s->out->string, s->err->string) == 0) {
		int open_flags = 0;

		if (s->io_flags > 0)
			open_flags = O_APPEND;
		else
			open_flags = O_TRUNC;

		filename = get_word(s->out);
		fd_ptr[1] = open(filename, open_flags | O_CREAT | O_WRONLY, 0666);
		free(filename);
		dup2(fd_ptr[1], 1);
		dup2(fd_ptr[1], 2);
	} else {
		if (s->out != NULL) {
			if (!s->out->expand) {
				filename = get_word(s->out);
				fd_ptr[1] = open(filename, ((s->io_flags & 1) == 1 ? O_APPEND : O_TRUNC) | O_CREAT | O_WRONLY, 0666);
				dup2(fd_ptr[1], 1);
			} else {
				fd_ptr[1] = *(int *)(s->out->string);
				dup2(fd_ptr[1], 1);
				close(fd_ptr[1]);
			}
		}

		if (s->err != NULL) {
			filename = get_word(s->err);
			fd_ptr[2] = open(filename, ((s->io_flags & 2) == 2 ? O_APPEND : O_TRUNC) | O_CREAT | O_WRONLY, 0666);
			free(filename);
			dup2(fd_ptr[2], 2);
		}
	}

	s->aux = (void *)fd_ptr;
}

/**
 * Parse a simple command (internal, environment variable assignment,
 * external command).
 */
static int parse_simple(simple_command_t *s, int level, command_t *father)
{
	/* TODO: Sanity checks. */
	if (s == NULL)
		return -1;

	// check for words in s
	DIE(s->verb == NULL, "simple:verb_null");
	DIE(s->up != father, "simple:up_not_father");

	// obtaining command
	char *path = get_word(s->verb);

	/* TODO: If builtin command, execute the command. */
	if (!strcmp(path, "cd")) {
		free(path);
		redirect_fd(s);

		bool retVal = shell_cd(s->params);

		retrieve_standard_fd(s);

		if (retVal)
			return 0;

		return -1;
	}

	if (!strcmp(path, "pwd")) {
		free(path);
		redirect_fd(s);
		shell_pwd();
		retrieve_standard_fd(s);
		return 0;
	}

	if (!strcmp(path, "exit") || !strcmp(path, "quit")) {
		free(path);
		return shell_exit();
	}

	/* TODO: If variable assignment, execute the assignment and return
	 * the exit status.
	 */

	if (s->verb->next_part != NULL && !strcmp(s->verb->next_part->string, "=")) {
		char *name, *val;

		DIE(s->verb->expand == true, "simple:ref_var_name");
		name = (char *)s->verb->string;
		DIE(name == NULL, "simple:null_var_name");

		val = NULL;
		word_t *ptr = s->verb->next_part->next_part;

		while (ptr) {
			DIE(ptr->string == NULL, "simple:null_var_string");
			char *subval;

			if (ptr->expand) {
				subval = getenv(ptr->string);

				if (subval == NULL)
					subval = "";
			} else {
				subval = (char *)ptr->string;
			}

			if (val == NULL)
				val = calloc(strlen(subval) + 1, 1);
			else
				val = realloc(val, strlen(val) + strlen(subval) + 1);

			strcat(val, subval);
			ptr = ptr->next_part;
		}

		if (val == NULL)
			val = calloc(1, 1);

		DIE(setenv(name, val, 1) != 0, "simple:setenv_final");
		return 0;
	}

	/* TODO: If external command:
	 *   1. Fork new process
	 *     2c. Perform redirections in child
	 *     3c. Load executable in child
	 *   2. Wait for child
	 *   3. Return exit status
	 */

	pid_t child_pid = fork();
	int processStatus;

	DIE(child_pid < 0, "simple:ext_fork");

	if (child_pid == 0) {
		int argc;
		char **argv = get_argv(s, &argc);

		redirect_fd(s);
		free(s->aux);
		int rc = execvp(path, argv);

		if (rc == -1)
			printf("Execution failed for \'%s\'\n", path);

		exit(-1);
	}

	DIE(wait(&processStatus) != child_pid, "simple:ext_wait");
	return WEXITSTATUS(processStatus); /* TODO: Replace with actual exit status. */
}

/**
 * Process two commands in parallel, by creating two children.
 */
static bool run_in_parallel(command_t *cmd1, command_t *cmd2, int level,
		command_t *father)
{
	/* TODO: Execute cmd1 and cmd2 simultaneously. */
	pid_t child1, child2;
	int retVal1, retVal2;

	child1 = fork();
	DIE(child1 < 0, "parallel:fork1");

	if (child1 == 0)
		exit(parse_command(cmd1, level, father));

	child2 = fork();
	DIE(child2 < 0, "parallel:fork2");
	if (child2 == 0)
		exit(parse_command(cmd2, level, father));

	waitpid(child1, &retVal1, 0);
	waitpid(child2, &retVal2, 0);

	return WEXITSTATUS(retVal2) == 0; /* TODO: Replace with actual exit status. */
}

/**
 * Run commands by creating an anonymous pipe (cmd1 | cmd2).
 */
static bool run_on_pipe(command_t *cmd1, command_t *cmd2, int level,
		command_t *father)
{
	/* TODO: Redirect the output of cmd1 to the input of cmd2. */
	int pipefd[2];

	DIE(pipe(pipefd) != 0, "pipe:failed_pipe");

	command_t *lhs_ptr = cmd1;

	while (!lhs_ptr->scmd)
		lhs_ptr = lhs_ptr->cmd2;

	if (!lhs_ptr->scmd->out)
		lhs_ptr->scmd->out = calloc(1, sizeof(word_t));
	if (lhs_ptr->scmd->out->string)
		free((void *)lhs_ptr->scmd->out->string);
	lhs_ptr->scmd->out->string = malloc(sizeof(int));

	int *ptr = (int *)lhs_ptr->scmd->out->string;

	lhs_ptr->scmd->out->expand = true;
	*ptr = pipefd[1];

	command_t *rhs_ptr = cmd2;

	while (!rhs_ptr->scmd)
		rhs_ptr = rhs_ptr->cmd1;

	if (!rhs_ptr->scmd->in)
		rhs_ptr->scmd->in = calloc(1, sizeof(word_t));
	if (rhs_ptr->scmd->in->string)
		free((void *)rhs_ptr->scmd->in->string);
	rhs_ptr->scmd->in->string = malloc(sizeof(int));

	ptr = (int *)rhs_ptr->scmd->in->string;

	rhs_ptr->scmd->in->expand = true;
	*ptr = pipefd[0];

	pid_t child1, child2;
	int retVal1, retVal2;

	child1 = fork();
	DIE(child1 < 0, "pipe:fork1");

	if (child1 == 0) {
		close(pipefd[0]);
		exit(parse_command(cmd1, level, father));
	}

	child2 = fork();
	DIE(child2 < 0, "pipe:fork2");
	if (child2 == 0) {
		close(pipefd[1]);
		exit(parse_command(cmd2, level, father));
	}

	close(pipefd[0]);
	close(pipefd[1]);
	waitpid(child1, &retVal1, 0);
	printf("%d\n", child2);
	waitpid(child2, &retVal2, 0);

	free((void *)lhs_ptr->scmd->out->string);
	free((void *)rhs_ptr->scmd->in->string);
	free(lhs_ptr->scmd->out);
	free(rhs_ptr->scmd->in);

	return WEXITSTATUS(retVal2) == 0;
}

/**
 * Parse and execute a command.
 */
int parse_command(command_t *c, int level, command_t *father)
{
	/* TODO: sanity checks */
	DIE(c == NULL, "command:command_null");

	if (c->op == OP_NONE) {
		DIE(c->scmd == NULL, "command:scmd_null");
	} else {
		DIE(c->cmd1 == NULL, "command:cmd1_null");
		DIE(c->cmd2 == NULL, "command:cmd2_null");
	}

	if (c->op == OP_NONE)
		/* TODO: Execute a simple command. */
		return parse_simple(c->scmd, level, c);

	int result_pool = 0;

	switch (c->op) {
	case OP_SEQUENTIAL:
		/* TODO: Execute the commands one after the other. */
		if (parse_command(c->cmd1, level + 1, c) != 0)
			result_pool = -1;
		if (parse_command(c->cmd2, level + 1, c) != 0)
			result_pool = -1;
		break;

	case OP_PARALLEL:
		/* TODO: Execute the commands simultaneously. */
		if (run_in_parallel(c->cmd1, c->cmd2, level + 1, c) == false)
			result_pool = -1;
		break;

	case OP_CONDITIONAL_NZERO:
		/* TODO: Execute the second command only if the first one
		 * returns non zero.
		 */
		if (parse_command(c->cmd1, level + 1, c) != 0)
			result_pool = -1;
		if (result_pool == -1)
			if (parse_command(c->cmd2, level + 1, c) == 0)
				result_pool = 0;
		break;

	case OP_CONDITIONAL_ZERO:
		/* TODO: Execute the second command only if the first one
		 * returns zero.
		 */
		if (parse_command(c->cmd1, level + 1, c) != 0)
			result_pool = -1;
		if (result_pool == 0)
			if (parse_command(c->cmd2, level + 1, c) != 0)
				result_pool = -1;
		break;

	case OP_PIPE:
		/* TODO: Redirect the output of the first command to the
		 * input of the second.
		 */
		if (run_on_pipe(c->cmd1, c->cmd2, level + 1, c) == false)
			result_pool = -1;
		break;

	default:
		return SHELL_EXIT;
	}

	return result_pool; /* TODO: Replace with actual exit code of command. */
}
