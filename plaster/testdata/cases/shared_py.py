import sys


def main(args):
    if not args:
        return 1
    run(args)
    return 0


def legacy_main(args):
    return main(args)
