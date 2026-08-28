import os
import lit.formats

config.name = 'lit_tests'

config.suffixes = ['.c']

config.test_format = lit.formats.ShTest()

config.test_source_root = os.path.dirname(__file__)

config.test_exec_root = os.path.join(os.path.dirname(__file__), '..', 'build')

config.substitutions.append(('%cc', 'fcc'))
config.substitutions.append(('%cpp', 'fcc -E -P'))
