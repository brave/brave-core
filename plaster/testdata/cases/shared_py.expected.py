import sys


def main(args):
    if not args:
        brave_logging.flush()
        return 1
    run(args)
    brave_logging.flush()
    return 0


