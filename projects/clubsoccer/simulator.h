#pragma once
#include <common/simulator.h>

namespace SIMULATOR {
	namespace CLUBSOCCER {
		class simulator : public SIMULATOR::simulator
		{
		public:
			simulator(std::ifstream& infile);
			~simulator();
			virtual team* createTeam(const std::string& inName) override;
		protected:
			virtual void simulateFutureGames(unsigned long long runs) override;
			virtual void output() override;
		private:
			virtual void initializeRecordLabels(unsigned int seasonLength) override;
			virtual unsigned int calculateRecordBucketFromResults(const std::vector<unsigned int>& real, const std::vector<unsigned int>& proj) const override;
			virtual void processRegularSeasonGame(std::string& line) override;
			virtual void precalculateProbability(game* g) override;
			virtual void simulateOneFutureGame(game* g) override;
			virtual void sortTeams() override;

			// break ties in the half-open range [first,last)
			void breakTie(std::vector<team*>::iterator first, std::vector<team*>::iterator last);

			unsigned long long totalRuns;
		};
	}
}