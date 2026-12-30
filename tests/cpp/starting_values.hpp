/* What the written source, which reads every public header, and main.cpp share. */
#ifndef TB_STARTING_VALUES_HPP
#define TB_STARTING_VALUES_HPP

/* Takes a value so that making it is not a warning. */
template <typename value_type> void use(const value_type &value)
{
    (void)value;
}

/* Gives a value of each type that has a starting one. */
void use_starting_values();

#endif
