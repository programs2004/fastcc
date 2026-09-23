import os
import lit.formats

config.name = 'tests'

config.suffixes = ['.c']
config.excludes = ['has_builtin.c', 'has_constexpr_builtin.c']

config.test_format = lit.formats.ShTest()
config.test_exec_root = os.path.join(os.path.dirname(__file__), '..', 'build')
config.test_source_root = os.path.dirname(__file__)

config.substitutions.append(('%cc', 'fcc'))
config.substitutions.append(('%cpp', 'fcc -E -P'))
